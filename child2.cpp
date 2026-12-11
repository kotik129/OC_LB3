#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <semaphore.h>

struct SharedBuf {
    int ready;
    int end;
    int len;
    char data[4096];
};

bool is_vowel(unsigned char c) {
    if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
    return c == 'a' || c == 'e' || c == 'i' ||
           c == 'o' || c == 'u' || c == 'y';
}

int main(int argc, char **argv) {
    if (argc != 4) {
        write(STDERR_FILENO, "usage: child <file> <shm> <sem>\n", 32);
        return 1;
    }

    const char *fname = argv[1];
    const char *shm_name = argv[2];
    const char *sem_name = argv[3];

    int fd = open(fname, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd == -1) {
        write(STDERR_FILENO, "open failed\n", 12);
        return 1;
    }

    int shm_fd = shm_open(shm_name, O_RDWR, 0644);
    if (shm_fd == -1) {
        write(STDERR_FILENO, "shm_open failed\n", 16);
        close(fd);
        return 1;
    }

    SharedBuf *buf = (SharedBuf *)mmap(NULL, sizeof(SharedBuf),
                                       PROT_READ | PROT_WRITE,
                                       MAP_SHARED, shm_fd, 0);
    if (buf == MAP_FAILED) {
        write(STDERR_FILENO, "mmap failed\n", 12);
        close(shm_fd);
        close(fd);
        return 1;
    }
    close(shm_fd);

    sem_t *sem = sem_open(sem_name, 0);
    if (sem == SEM_FAILED) {
        write(STDERR_FILENO, "sem_open failed\n", 16);
        munmap(buf, sizeof(SharedBuf));
        close(fd);
        return 1;
    }

    char out[4096];

    while (true) {
        if (sem_wait(sem) == -1) {
            write(STDERR_FILENO, "sem_wait failed\n", 16);
            break;
        }

        if (buf->end) break;
        if (!buf->ready) {
            sem_post(sem);
            continue;
        }

        int n = buf->len;
        int k = 0;
        for (int i = 0; i < n; ++i) {
            if (!is_vowel((unsigned char)buf->data[i])) {
                out[k++] = buf->data[i];
            }
        }

        buf->ready = 0;
        sem_post(sem);

        if (k > 0) {
            if (write(fd, out, k) != k) {
                write(STDERR_FILENO, "write file failed\n", 18);
                break;
            }
            if (write(STDOUT_FILENO, out, k) != k) {
                write(STDERR_FILENO, "write stdout failed\n", 20);
                break;
            }
        }
    }

    sem_close(sem);
    munmap(buf, sizeof(SharedBuf));
    close(fd);
    return 0;
}