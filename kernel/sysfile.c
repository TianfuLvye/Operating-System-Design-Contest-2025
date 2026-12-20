//
// File-system system calls.
// Mostly argument checking, since we don't trust
// user code, and calls into file.c and fs.c.
//


#include "include/types.h"
#include "include/riscv.h"
#include "include/param.h"
#include "include/stat.h"
#include "include/spinlock.h"
#include "include/proc.h"
#include "include/sleeplock.h"
#include "include/file.h"
#include "include/pipe.h"
#include "include/fcntl.h"
#include "include/fat32.h"
#include "include/syscall.h"
#include "include/string.h"
#include "include/printf.h"
#include "include/vm.h"
#include "include/kalloc.h"

#define AT_FDCWD       (-100)
#define AT_REMOVEDIR   0x200
#define L_O_ACCMODE    0x3
#define L_O_CREAT      0x40
#define L_O_EXCL       0x80
#define L_O_TRUNC      0x200
#define L_O_DIRECTORY  0x10000
// 实验用户库使用的目录标志。
#define U_O_DIRECTORY  0x0200000

struct linux_dirent64 {
  uint64 d_ino;
  long d_off;
  ushort d_reclen;
  uchar d_type;
  char d_name[FAT32_MAX_FILENAME + 1];
};

// Fetch the nth word-sized system call argument as a file descriptor
// and return both the descriptor and the corresponding struct file.
static int
argfd(int n, int *pfd, struct file **pf)
{
  int fd;
  struct file *f;

  if(argint(n, &fd) < 0)
    return -1;
  if(fd < 0 || fd >= NOFILE || (f=myproc()->ofile[fd]) == NULL)
    return -1;
  if(pfd)
    *pfd = fd;
  if(pf)
    *pf = f;
  return 0;
}

// Allocate a file descriptor for the given file.
// Takes over file reference from caller on success.
static int
fdalloc(struct file *f)
{
  int fd;
  struct proc *p = myproc();

  for(fd = 0; fd < NOFILE; fd++){
    if(p->ofile[fd] == 0){
      p->ofile[fd] = f;
      return fd;
    }
  }
  return -1;
}

uint64
sys_dup(void)
{
  struct file *f;
  int fd;

  if(argfd(0, 0, &f) < 0)
    return -1;
  if((fd=fdalloc(f)) < 0)
    return -1;
  filedup(f);
  return fd;
}

uint64
sys_dup3(void)
{
  struct proc *p = myproc();
  struct file *f, *old;
  int oldfd, newfd, flags;

  if(argfd(0, &oldfd, &f) < 0 || argint(1, &newfd) < 0 || argint(2, &flags) < 0)
    return -1;
  if(newfd < 0 || newfd >= NOFILE || newfd == oldfd || flags != 0)
    return -1;
  old = p->ofile[newfd];
  p->ofile[newfd] = filedup(f);
  if(old)
    fileclose(old);
  return newfd;
}

uint64
sys_read(void)
{
  struct file *f;
  int n;
  uint64 p;

  if(argfd(0, 0, &f) < 0 || argint(2, &n) < 0 || argaddr(1, &p) < 0 || n < 0)
    return -1;
  return fileread(f, p, n);
}

uint64
sys_write(void)
{
  struct file *f;
  int n;
  uint64 p;

  if(argfd(0, 0, &f) < 0 || argint(2, &n) < 0 || argaddr(1, &p) < 0)
    return -1;

  return filewrite(f, p, n);
}

uint64
sys_close(void)
{
  int fd;
  struct file *f;

  if(argfd(0, &fd, &f) < 0)
    return -1;
  myproc()->ofile[fd] = 0;
  fileclose(f);
  return 0;
}

uint64
sys_fstat(void)
{
  struct file *f;
  uint64 st; // user pointer to struct stat

  if(argfd(0, 0, &f) < 0 || argaddr(1, &st) < 0)
    return -1;
  return filestat(f, st);
}

struct kstat{
  uint64 st_dev;
  uint64 st_ino;
  uint32 st_mode;
  uint32 st_nlink;
  uint32 st_uid;
  uint32 st_gid;
  uint64 st_rdev;
  unsigned long __pad;
  long st_size;
  uint32 st_blksize;
  int __pad2;
  uint64 st_blocks;
  long st_atime_sec;
  long st_atime_nsec;
  long st_mtime_sec;
  long st_mtime_nsec;
  long st_ctime_sec;
  long st_ctime_nsec;
  unsigned __unused[2];
};

uint64
sys_fstat_linux(void)
{
  struct file *f;
  uint64 addr;
  struct kstat kst;
  if(argfd(0, 0, &f) < 0 || argaddr(1, &addr) < 0)
    return -1;
  if(f->type != FD_ENTRY)
    return -1;

  memset(&kst, 0, sizeof(kst));
  elock(f->ep);
  kst.st_dev = f->ep->dev;
  kst.st_ino = einumber(f->ep);
  kst.st_mode = (f->ep->attribute & ATTR_DIRECTORY) ? 0040000 | 0777 : 0100000 | 0666;
  if(f->ep->attribute & ATTR_READ_ONLY)
    kst.st_mode &= ~0222;
  kst.st_nlink = f->ep->valid == -1 ? 0 : 1;
  kst.st_size = f->ep->file_size;
  kst.st_blksize = 512;
  kst.st_blocks = eblocks(f->ep);
  eunlock(f->ep);

  if(copyout2(addr, (char*) &kst, sizeof(kst)) < 0)
    return -1;
  return 0;
}

static struct dirent*
createat(struct dirent *base, char *path, short type, int attr, int exclusive)
{
  struct dirent *ep, *dp;
  char name[FAT32_MAX_FILENAME + 1];

  if((dp = enameparentat(base, path, name)) == NULL)
    return NULL;

  if(name[0] == 0 || strncmp(name, ".", 2) == 0 || strncmp(name, "..", 3) == 0) {
    eput(dp);
    return NULL;
  }

  elock(dp);
  if(exclusive && (ep = dirlookup(dp, name, NULL)) != NULL) {
    eunlock(dp);
    eput(ep);
    eput(dp);
    return NULL;
  }
  if ((ep = ealloc(dp, name, type == T_DIR ? ATTR_DIRECTORY : attr)) == NULL) {
    eunlock(dp);
    eput(dp);
    return NULL;
  }
  
  if ((type == T_DIR && !(ep->attribute & ATTR_DIRECTORY)) ||
      (type == T_FILE && (ep->attribute & ATTR_DIRECTORY))) {
    eunlock(dp);
    eput(ep);
    eput(dp);
    return NULL;
  }

  eunlock(dp);
  eput(dp);

  elock(ep);
  return ep;
}

static struct dirent*
create(char *path, short type)
{
  return createat(NULL, path, type, 0, type == T_DIR);
}

// 返回借用的目录引用，使用期间由 cwd 或打开文件持有。
static int
atbase(int dirfd, char *path, struct dirent **base)
{
  struct file *f;
  *base = NULL;
  if(path[0] == 0)
    return -1;
  if(path[0] == '/' || dirfd == AT_FDCWD)
    return 0;
  if(dirfd < 0 || dirfd >= NOFILE || (f = myproc()->ofile[dirfd]) == NULL)
    return -1;
  if(f->type != FD_ENTRY || !(f->ep->attribute & ATTR_DIRECTORY))
    return -1;
  *base = f->ep;
  return 0;
}

uint64
sys_open(void)
{
  char path[FAT32_MAX_PATH];
  int fd, omode;
  struct file *f;
  struct dirent *ep;

  if(argstr(0, path, FAT32_MAX_PATH) < 0 || argint(1, &omode) < 0)
    return -1;

  if(omode & O_CREATE){
    ep = create(path, T_FILE);
    if(ep == NULL){
      return -1;
    }
  } else {
    if((ep = ename(path)) == NULL){
      return -1;
    }
    elock(ep);
    if((ep->attribute & ATTR_DIRECTORY) && omode != O_RDONLY){
      eunlock(ep);
      eput(ep);
      return -1;
    }
  }

  if((f = filealloc()) == NULL || (fd = fdalloc(f)) < 0){
    if (f) {
      fileclose(f);
    }
    eunlock(ep);
    eput(ep);
    return -1;
  }

  if(!(ep->attribute & ATTR_DIRECTORY) && (omode & O_TRUNC)){
    etrunc(ep);
  }

  f->type = FD_ENTRY;
  f->off = (omode & O_APPEND) ? ep->file_size : 0;
  f->ep = ep;
  f->readable = !(omode & O_WRONLY);
  f->writable = (omode & O_WRONLY) || (omode & O_RDWR);

  eunlock(ep);

  return fd;
}

uint64
sys_openat(void)
{
  char path[FAT32_MAX_PATH];
  int fd, flags, dirfd, mode, access;
  struct file *f;
  struct dirent *ep, *base;

  if(argint(0, &dirfd) < 0 || argstr(1, path, FAT32_MAX_PATH) < 0 ||
     argint(2, &flags) < 0 || argint(3, &mode) < 0 || atbase(dirfd, path, &base) < 0)
    return -1;

  access = flags & L_O_ACCMODE;
  if(flags & U_O_DIRECTORY)
    flags = (flags & ~U_O_DIRECTORY) | L_O_DIRECTORY;
  if(access == L_O_ACCMODE ||
     (flags & ~(L_O_ACCMODE | L_O_CREAT | L_O_EXCL | L_O_TRUNC | L_O_DIRECTORY)))
    return -1;
  if((flags & L_O_TRUNC) && access == O_RDONLY)
    return -1;
  if(flags & L_O_CREAT){
    if(flags & L_O_DIRECTORY)
      return -1;
    ep = createat(base, path, T_FILE, 0, flags & L_O_EXCL);
    if(ep == NULL)
      return -1;
  } else {
    if((ep = enameat(base, path)) == NULL)
      return -1;
    elock(ep);
  }
  if(((ep->attribute & ATTR_DIRECTORY) && access != O_RDONLY) ||
     ((flags & L_O_DIRECTORY) && !(ep->attribute & ATTR_DIRECTORY)) ||
     ((ep->attribute & ATTR_READ_ONLY) && access != O_RDONLY)) {
    eunlock(ep);
    eput(ep);
    return -1;
  }

  if((f = filealloc()) == NULL || (fd = fdalloc(f)) < 0){
    if (f) {
      fileclose(f);
    }
    eunlock(ep);
    eput(ep);
    return -1;
  }

  if(!(ep->attribute & ATTR_DIRECTORY) && (flags & L_O_TRUNC)){
    etrunc(ep);
  }

  f->type = FD_ENTRY;
  f->off = 0;
  f->ep = ep;
  f->readable = access != O_WRONLY;
  f->writable = access != O_RDONLY;

  eunlock(ep);
  return fd;
}

uint64
sys_mkdir(void)
{
  char path[FAT32_MAX_PATH];
  struct dirent *ep;

  if(argstr(0, path, FAT32_MAX_PATH) < 0 || (ep = create(path, T_DIR)) == 0){
    return -1;
  }
  eunlock(ep);
  eput(ep);
  return 0;
}

uint64
sys_mkdirat(void)
{
  char path[FAT32_MAX_PATH];
  int dirfd, mode;
  struct dirent *base, *ep;

  if(argint(0, &dirfd) < 0 || argstr(1, path, sizeof(path)) < 0 ||
     argint(2, &mode) < 0 || atbase(dirfd, path, &base) < 0)
    return -1;
  ep = createat(base, path, T_DIR, 0, 1);
  if(ep == NULL)
    return -1;
  eunlock(ep);
  eput(ep);
  return 0;
}

uint64
sys_chdir(void)
{
  char path[FAT32_MAX_PATH];
  struct dirent *ep;
  struct proc *p = myproc();
  
  if(argstr(0, path, FAT32_MAX_PATH) < 0 || (ep = ename(path)) == NULL){
    return -1;
  }
  elock(ep);
  if(!(ep->attribute & ATTR_DIRECTORY)){
    eunlock(ep);
    eput(ep);
    return -1;
  }
  eunlock(ep);
  eput(p->cwd);
  p->cwd = ep;
  return 0;
}

uint64
sys_pipe(void)
{
  uint64 fdarray; // user pointer to array of two integers
  struct file *rf, *wf;
  int fd0, fd1;
  struct proc *p = myproc();

  if(argaddr(0, &fdarray) < 0)
    return -1;
  if(pipealloc(&rf, &wf) < 0)
    return -1;
  fd0 = -1;
  if((fd0 = fdalloc(rf)) < 0 || (fd1 = fdalloc(wf)) < 0){
    if(fd0 >= 0)
      p->ofile[fd0] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  // if(copyout(p->pagetable, fdarray, (char*)&fd0, sizeof(fd0)) < 0 ||
  //    copyout(p->pagetable, fdarray+sizeof(fd0), (char *)&fd1, sizeof(fd1)) < 0){
  if(copyout2(fdarray, (char*)&fd0, sizeof(fd0)) < 0 ||
     copyout2(fdarray+sizeof(fd0), (char *)&fd1, sizeof(fd1)) < 0){
    p->ofile[fd0] = 0;
    p->ofile[fd1] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  return 0;
}

uint64
sys_pipe2(void)
{
  int flags;
  if(argint(1, &flags) < 0 || flags != 0)
    return -1;
  return sys_pipe();
}

uint64
sys_mount(void)
{
  char source[FAT32_MAX_PATH], target[FAT32_MAX_PATH], type[16];
  uint64 flags, data;
  if(argstr(0, source, sizeof(source)) <= 0 || argstr(1, target, sizeof(target)) <= 0 ||
     argstr(2, type, sizeof(type)) <= 0 || argaddr(3, &flags) < 0 || argaddr(4, &data) < 0)
    return -1;
  if(strncmp(type, "vfat", sizeof(type)) != 0 || flags != 0 || data != 0)
    return -1;
  return emount(source, target);
}

uint64
sys_umount2(void)
{
  char target[FAT32_MAX_PATH];
  int flags;
  if(argstr(0, target, sizeof(target)) <= 0 || argint(1, &flags) < 0 || flags != 0)
    return -1;
  return eumount(target);
}

// To open console device.
uint64
sys_dev(void)
{
  int fd, omode;
  int major, minor;
  struct file *f;

  if(argint(0, &omode) < 0 || argint(1, &major) < 0 || argint(2, &minor) < 0){
    return -1;
  }

  if(omode & O_CREATE){
    panic("dev file on FAT");
  }

  if(major < 0 || major >= NDEV)
    return -1;

  if((f = filealloc()) == NULL || (fd = fdalloc(f)) < 0){
    if(f)
      fileclose(f);
    return -1;
  }

  f->type = FD_DEVICE;
  f->off = 0;
  f->ep = 0;
  f->major = major;
  f->readable = !(omode & O_WRONLY);
  f->writable = (omode & O_WRONLY) || (omode & O_RDWR);

  return fd;
}

// To support ls command
uint64
sys_readdir(void)
{
  struct file *f;
  uint64 p;

  if(argfd(0, 0, &f) < 0 || argaddr(1, &p) < 0)
    return -1;
  return dirnext(f, p);
}

uint64
sys_getdents64(void)
{
  struct file *f;
  uint64 addr;
  int len, total = 0, count, ret;
  struct dirent de;
  struct linux_dirent64 record;

  if(argfd(0, NULL, &f) < 0 || argaddr(1, &addr) < 0 || argint(2, &len) < 0 || len <= 0)
    return -1;
  if(f->type != FD_ENTRY || !f->readable || !(f->ep->attribute & ATTR_DIRECTORY))
    return -1;

  elock(f->ep);
  for(;;) {
    memset(&de, 0, sizeof(de));
    ret = enext(f->ep, &de, f->off, &count);
    if(ret < 0)
      break;
    if(ret == 0) {
      f->off += count * 32;
      continue;
    }
    memset(&record, 0, sizeof(record));
    record.d_reclen = (__builtin_offsetof(struct linux_dirent64, d_name) +
                      strlen(de.filename) + 1 + 7) & ~7;
    if(record.d_reclen > len - total) {
      if(total == 0)
        total = -1;
      break;
    }
    de.parent = f->ep;
    de.off = f->off;
    record.d_ino = einumber(&de);
    if(strncmp(de.filename, ".", 2) == 0)
      record.d_ino = einumber(f->ep);
    else if(strncmp(de.filename, "..", 3) == 0)
      record.d_ino = einumber(f->ep->parent ? f->ep->parent : f->ep);
    record.d_off = f->off + count * 32;
    record.d_type = (de.attribute & ATTR_DIRECTORY) ? 4 : 8;
    safestrcpy(record.d_name, de.filename, sizeof(record.d_name));
    if(copyout2(addr + total, (char *)&record, record.d_reclen) < 0) {
      if(total == 0)
        total = -1;
      break;
    }
    total += record.d_reclen;
    f->off = record.d_off;
  }
  eunlock(f->ep);
  return total;
}

// get absolute cwd string
uint64
sys_getcwd(void)
{
  uint64 addr;
  int size;
  if (argaddr(0, &addr) < 0 || argint(1, &size) < 0)
    return 0;

  struct dirent *de = myproc()->cwd;
  char path[FAT32_MAX_PATH];
  char *s;
  int len;

  if (de->parent == NULL) {
    s = "/";
  } else {
    s = path + FAT32_MAX_PATH - 1;
    *s = '\0';
    while (de->parent) {
      len = strlen(de->filename);
      s -= len;
      if (s <= path)          // can't reach root "/"
        return 0;
      strncpy(s, de->filename, len);
      *--s = '/';
      de = de->parent;
    }
  }
  if (strlen(s) + 1 > size)
    return 0;
  // if (copyout(myproc()->pagetable, addr, s, strlen(s) + 1) < 0)
  if (copyout2(addr, s, strlen(s) + 1) < 0)
    return 0;
  
  return addr;

}

// Is the directory dp empty except for "." and ".." ?
static int
isdirempty(struct dirent *dp)
{
  struct dirent ep;
  int count;
  int ret;
  uint off = 2 * 32;
  ep.valid = 0;
  while((ret = enext(dp, &ep, off, &count)) == 0)
    off += count * 32;
  return ret == -1;
}

uint64
sys_unlinkat(void)
{
  char path[FAT32_MAX_PATH];
  int dirfd, flags;
  struct dirent *base, *dp, *ep;
  char name[FAT32_MAX_FILENAME + 1];

  if(argint(0, &dirfd) < 0 || argstr(1, path, sizeof(path)) < 0 ||
     argint(2, &flags) < 0 || (flags & ~AT_REMOVEDIR) || atbase(dirfd, path, &base) < 0)
    return -1;
  dp = enameparentat(base, path, name);
  if(dp == NULL)
    return -1;
  if(strncmp(name, ".", 2) == 0 || strncmp(name, "..", 3) == 0) {
    eput(dp);
    return -1;
  }
  elock(dp);
  ep = dirlookup(dp, name, NULL);
  eunlock(dp);
  eput(dp);
  if(ep == NULL)
    return -1;
  elock(ep);
  int isdir = (ep->attribute & ATTR_DIRECTORY) != 0;
  if(ep->parent == NULL || emounted(ep) || isdir != ((flags & AT_REMOVEDIR) != 0) ||
     (isdir && !isdirempty(ep)) || (!isdir && path[strlen(path) - 1] == '/')) {
    eunlock(ep);
    eput(ep);
    return -1;
  }
  elock(ep->parent);
  eremove(ep);
  eunlock(ep->parent);
  eunlock(ep);
  eput(ep);
  return 0;
}

uint64
sys_remove(void)
{
  char path[FAT32_MAX_PATH];
  struct dirent *ep;
  int len;
  if((len = argstr(0, path, FAT32_MAX_PATH)) <= 0)
    return -1;

  char *s = path + len - 1;
  while (s >= path && *s == '/') {
    s--;
  }
  if (s >= path && *s == '.' && (s == path || *--s == '/')) {
    return -1;
  }
  
  if((ep = ename(path)) == NULL){
    return -1;
  }
  elock(ep);
  if(ep->parent == NULL || emounted(ep) ||
     ((ep->attribute & ATTR_DIRECTORY) && !isdirempty(ep))){
      eunlock(ep);
      eput(ep);
      return -1;
  }
  elock(ep->parent);      // Will this lead to deadlock?
  eremove(ep);
  eunlock(ep->parent);
  eunlock(ep);
  eput(ep);

  return 0;
}

// Must hold too many locks at a time! It's possible to raise a deadlock.
// Because this op takes some steps, we can't promise
uint64
sys_rename(void)
{
  char old[FAT32_MAX_PATH], new[FAT32_MAX_PATH];
  if (argstr(0, old, FAT32_MAX_PATH) < 0 || argstr(1, new, FAT32_MAX_PATH) < 0) {
      return -1;
  }

  struct dirent *src = NULL, *dst = NULL, *pdst = NULL;
  int srclock = 0;
  char *name;
  if ((src = ename(old)) == NULL || (pdst = enameparent(new, old)) == NULL
      || (name = formatname(old)) == NULL) {
    goto fail;          // src doesn't exist || dst parent doesn't exist || illegal new name
  }
  for (struct dirent *ep = pdst; ep != NULL; ep = ep->parent) {
    if (ep == src) {    // In what universe can we move a directory into its child?
      goto fail;
    }
  }

  uint off;
  elock(src);     // must hold child's lock before acquiring parent's, because we do so in other similar cases
  srclock = 1;
  if(emounted(src) || src->origin || pdst->origin)
    goto fail;
  elock(pdst);
  dst = dirlookup(pdst, name, &off);
  if (dst != NULL) {
    eunlock(pdst);
    if (src == dst || emounted(dst)) {
      goto fail;
    } else if (src->attribute & dst->attribute & ATTR_DIRECTORY) {
      elock(dst);
      if (!isdirempty(dst)) {    // it's ok to overwrite an empty dir
        eunlock(dst);
        goto fail;
      }
      elock(pdst);
    } else {                    // src is not a dir || dst exists and is not an dir
      goto fail;
    }
  }

  if (dst) {
    eremove(dst);
    eunlock(dst);
  }
  memmove(src->filename, name, FAT32_MAX_FILENAME);
  emake(pdst, src, off);
  if (src->parent != pdst) {
    eunlock(pdst);
    elock(src->parent);
  }
  eremove(src);
  eunlock(src->parent);
  struct dirent *psrc = src->parent;  // src must not be root, or it won't pass the for-loop test
  src->parent = edup(pdst);
  src->off = off;
  src->valid = 1;
  eunlock(src);

  eput(psrc);
  if (dst) {
    eput(dst);
  }
  eput(pdst);
  eput(src);

  return 0;

fail:
  if (srclock)
    eunlock(src);
  if (dst)
    eput(dst);
  if (pdst)
    eput(pdst);
  if (src)
    eput(src);
  return -1;
}


uint64
sys_mmap(void)
{
  uint64 addr, len, offset;
  int prot, flags, fd, npages, slot, perm;
  struct file* f;
  struct proc* p = myproc();

  if(argaddr(0, &addr) < 0 || argaddr(1, &len) < 0 || argint(2, &prot) < 0 || argint(3, &flags) < 0 || argfd(4, &fd, &f) < 0 || argaddr(5, &offset) < 0)
    return -1;
  if(len == 0 || f->type != FD_ENTRY)
    return -1;

  slot = -1;
  for(int i = 0; i < NVMA; i++){
    if(p->vmas[i].valid == 0){
      slot = i;
      break;
    }
  }
  if(slot < 0)
    return -1;
  npages = (len + PGSIZE - 1) / PGSIZE;
  if(p->mmap_next == 0)
    p->mmap_next = MMAPBASE;
  addr = p->mmap_next;

  perm = PTE_U;
  if(prot & 0x1)
    perm |= PTE_R;
  if(prot & 0x2)
    perm |= PTE_W;
  if(prot & 0x4)
    perm |= PTE_X;

  elock(f->ep);
  for(int i = 0; i < npages; i++){
    char *mem = kalloc();
    uint n;
    if(mem == 0){
      eunlock(f->ep);
      if(i > 0)
        vmunmap(p->pagetable, addr, i, 1);
      return -1;
    }
    memset(mem, 0, PGSIZE);
    n = len - i * PGSIZE;
    if(n > PGSIZE)
      n = PGSIZE;
    if(n > 0)
      eread(f->ep, 0, (uint64)mem, offset + i * PGSIZE, n);
    if(mappages(p->pagetable, addr + i * PGSIZE, PGSIZE, (uint64)mem, perm) != 0){
      kfree(mem);
      eunlock(f->ep);
      if(i > 0){
        vmunmap(p->kpagetable, addr, i, 0);
        vmunmap(p->pagetable, addr, i, 1);
      }
      return -1;
    }
    if(mappages(p->kpagetable, addr + i * PGSIZE, PGSIZE, (uint64)mem, perm & ~PTE_U) != 0){
      vmunmap(p->pagetable, addr + i * PGSIZE, 1, 1);
      eunlock(f->ep);
      if(i > 0){
        vmunmap(p->kpagetable, addr, i, 0);
        vmunmap(p->pagetable, addr, i, 1);
      }
      return -1;
    }
  }
  eunlock(f->ep);

  p->mmap_next = addr + (uint64)npages * PGSIZE;
  p->vmas[slot].valid = 1;
  p->vmas[slot].start = addr;
  p->vmas[slot].npages = npages;
  return addr;
}

uint64
sys_munmap(void)
{
  uint64 addr, len;
  struct proc *p = myproc();

  if(argaddr(0, &addr) < 0 || argaddr(1, &len) < 0)
    return -1;

  for(int i = 0; i < NVMA; i++){
    if(p->vmas[i].valid && p->vmas[i].start == addr){
      vmunmap(p->kpagetable, addr, p->vmas[i].npages, 0);
      vmunmap(p->pagetable, addr, p->vmas[i].npages, 1);
      p->vmas[i].valid = 0;
      return 0;
    }
  }
  return -1;
}
