// init: The initial user-level program

#include "kernel/include/types.h"
#include "kernel/include/stat.h"
#include "kernel/include/file.h"
#include "kernel/include/fcntl.h"
#include "xv6-user/user.h"


int
main(void)
{
  int pid, wpid;

  // if(open("console", O_RDWR) < 0){
  //   mknod("console", CONSOLE, 0);
  //   open("console", O_RDWR);
  // }
  dev(O_RDWR, CONSOLE, 0);
  dup(0);  // stdout
  dup(0);  // stderr
  static char *tests[] = {"getcwd", "write", "getpid", "times", "uname",
    "wait", "clone", "fork", "execve", "getppid",
    "exit", "yield", "waitpid", "gettimeofday", "sleep",
    "brk", "mmap", "munmap",
    "dup", "dup2", "pipe", "open", "openat", "close", "getdents",
    "read", "mkdir_", "chdir", "unlink", "mount", "umount", "fstat"};
  for(int i = 0; i < NELEM(tests); i++){
    printf("init: starting %s\n", tests[i]);
    pid = fork();
    if(pid < 0){
      printf("init: fork failed\n");
      exit(1);
    }
    if(pid == 0){
      char *test_argv[] = {tests[i], 0, 0};
      if(strcmp(tests[i], "mount") == 0 ||
         strcmp(tests[i], "umount") == 0){
        test_argv[1] = "/dev/vda";
      }
      exec(tests[i], test_argv);
      printf("init: exec %s failed\n", tests[i]);
      exit(1);
    }

    for(;;){
      // this call to wait() returns if the shell exits,
      // or if a parentless process exits.
      wpid = wait((int *) 0);
      if(wpid == pid){
        // the shell exited; restart it.
        break;
      } else if(wpid < 0){
        printf("init: wait returned an error\n");
        exit(1);
      } else {
        // it was a parentless process; do nothing.
      }
    }
  }
  shutdown();
  return 0;
}
