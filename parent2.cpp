#include <unistd.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <semaphore.h>
#include <string>
#include <stdio.h>

struct SharedBuf {
    int ready;
    int end;
    int len;
    char data[4096];
};

char CHILD_PROG[] = "child";

bool read_line(std::string &line) {
    line.clear();
    char c;
    while (true) {
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n == 0) return !line.empty();
        if (n < 0) {
            write(STDERR_FILENO, "read failed\n", 12);
            return false;
        }
        if (c == '\n') return true;
        line.push_back(c);
    }
}

int main() {
    std::string file1, file2;

    write(STDOUT_FILENO, "file for child1: ", 17);
    if (!read_line(file1)) return 1;

    write(STDOUT_FILENO, "file for child2: ", 17);
    if (!read_line(file2)) return 1;

    
    char shm1_name[64], shm2_name[64];
    char sem1_name[64], sem2_name[64];
    snprintf(shm1_name, sizeof(shm1_name), "/shm1_%d", getpid());
    snprintf(shm2_name, sizeof(shm2_name), "/shm2_%d", getpid());
    snprintf(sem1_name, sizeof(sem1_name), "/sem1_%d", getpid());
    snprintf(sem2_name, sizeof(sem2_name), "/sem2_%d", getpid());

   
    int shm1_fd = shm_open(shm1_name, O_CREAT | O_RDWR, 0644);
    if (shm1_fd == -1) { write(STDERR_FILENO, "shm_open1 failed\n", 17); return 1; }
    if (ftruncate(shm1_fd, sizeof(SharedBuf)) == -1) { write(STDERR_FILENO, "ftruncate1 failed\n", 18); return 1; }
    SharedBuf *buf1 = (SharedBuf *)mmap(NULL, sizeof(SharedBuf),
                                        PROT_READ | PROT_WRITE,
                                        MAP_SHARED, shm1_fd, 0);
    if (buf1 == MAP_FAILED) { write(STDERR_FILENO, "mmap1 failed\n", 13); return 1; }
    close(shm1_fd);
    buf1->ready = 0; buf1->end = 0; buf1->len = 0;

    
    int shm2_fd = shm_open(shm2_name, O_CREAT | O_RDWR, 0644);
    if (shm2_fd == -1) { write(STDERR_FILENO, "shm_open2 failed\n", 17); return 1; }
    if (ftruncate(shm2_fd, sizeof(SharedBuf)) == -1) { write(STDERR_FILENO, "ftruncate2 failed\n", 18); return 1; }
    SharedBuf *buf2 = (SharedBuf *)mmap(NULL, sizeof(SharedBuf),
                                        PROT_READ | PROT_WRITE,
                                        MAP_SHARED, shm2_fd, 0);
    if (buf2 == MAP_FAILED) { write(STDERR_FILENO, "mmap2 failed\n", 13); return 1; }
    close(shm2_fd);
    buf2->ready = 0; buf2->end = 0; buf2->len = 0;

    
    sem_t *sem1 = sem_open(sem1_name, O_CREAT, 0644, 0);
    if (sem1 == SEM_FAILED) { write(STDERR_FILENO, "sem_open1 failed\n", 17); return 1; }
    sem_t *sem2 = sem_open(sem2_name, O_CREAT, 0644, 0);
    if (sem2 == SEM_FAILED) { write(STDERR_FILENO, "sem_open2 failed\n", 17); return 1; }

    
    char progpath[1024];
    ssize_t len = readlink("/proc/self/exe", progpath, sizeof(progpath) - 1);
    if (len == -1) { write(STDERR_FILENO, "readlink failed\n", 16); return 1; }
    while (len > 0 && progpath[len] != '/') --len;
    progpath[len] = '\0';

    std::string child_path(progpath);
    child_path.push_back('/');
    child_path.append(CHILD_PROG);

    
    pid_t pid1 = fork();
    if (pid1 == -1) { write(STDERR_FILENO, "fork1 failed\n", 13); return 1; }
    if (pid1 == 0) {
        char *args[] = { CHILD_PROG, (char *)file1.c_str(),
                         shm1_name, sem1_name, NULL };
        execv(child_path.c_str(), args);
        _exit(1);
    }

    
    pid_t pid2 = fork();
    if (pid2 == -1) { write(STDERR_FILENO, "fork2 failed\n", 13); return 1; }
    if (pid2 == 0) {
        char *args[] = { CHILD_PROG, (char *)file2.c_str(),
                         shm2_name, sem2_name, NULL };
        execv(child_path.c_str(), args);
        _exit(1);
    }

    write(STDOUT_FILENO, "enter lines:\n", 13);

    std::string line;
    int line_no = 0;

    while (read_line(line)) {
        if (line.empty()) break;
        ++line_no;

        SharedBuf *buf = (line_no % 2 == 1) ? buf1 : buf2;
        sem_t *sem = (line_no % 2 == 1) ? sem1 : sem2;

   
        while (buf->ready) {
            sem_wait(sem);  
        }

        if (line.size() >= sizeof(buf->data)) {
            write(STDERR_FILENO, "line too long\n", 14);
            break;
        }

        line.push_back('\n');
        line.copy(buf->data, line.size());
        buf->len = (int)line.size();
        buf->ready = 1;

        sem_post(sem);       
    }

    buf1->end = 1;
    buf2->end = 1;
    sem_post(sem1);
    sem_post(sem2);

    waitpid(pid1, NULL, 0);
    waitpid(pid2, NULL, 0);

    sem_close(sem1); sem_close(sem2);
    sem_unlink(sem1_name); sem_unlink(sem2_name);
    munmap(buf1, sizeof(SharedBuf)); munmap(buf2, sizeof(SharedBuf));
    shm_unlink(shm1_name); shm_unlink(shm2_name);

    write(STDOUT_FILENO, "done\n", 5);
    return 0;
}