#include <stdlib.h>
#include <string.h>
#include "vfs.h"
//#include <fat.h>

/***************************************************************************
 * File name manipulation utilities
 ***************************************************************************/
// strdup
//   duplicates a string (warning: allocates memory!)
char* strdup(const char *str)
{
	size_t siz;
	char *copy;

	siz = strlen(str) + 1;
	if ((copy = os_alloc(siz)) == NULL)
		return NULL;
	memcpy(copy, str, siz);
	return copy;
}

// -------------------- dirname ------------------------------------------
// returns parent's name (everything before the last '/')
char * dirname(char *path)
{
	char *dname=strdup(path);
	char *slash=NULL;
	char *p=dname;

	while(*p){
		if(*p=='/') slash=p;
		p++;
	}
  
	if(slash) *slash=0;
	if(*dname==0) strcpy(dname, "/");
	return dname;
}
  
// -------------------- basename ------------------------------------------
// returns the filename (everything after the last '/')
char * basename(char *path)
{
	char *p=path;
	char *slash=NULL;
	while(*p){
		if(*p=='/') slash=p;
		p++;
	}
	if(slash) return slash+1;
	else return path;
}

/***************************************************************************
 * Opened file descriptor array with Device associated to file descriptor
 ***************************************************************************/
FileObject * opened_fds[MAX_OPENED_FDS];

/***************************************************************************
 * Registered device table
 ***************************************************************************/
extern Device* device_table[];

/* dev_lookup
 *   search for a device represented by its name in the device table
 */
static Device *dev_lookup(char *path)
{
	char * dir = dirname(path);
	
	if (!dir)
		return NULL;
	if (!strcmp(dir,"/dev")) {
		os_free(dir);	/* allocated by os_alloc (strdup) */
	    int i=0;
	    char *devname = basename(path);
	    
    	Device *dev=device_table[0];
    	while (dev) {
        	if (!strcmp(devname,dev->name))
            	return dev;
        	dev=device_table[++i];
    	}
    } else os_free(dir);
    return NULL;
}

#ifdef _FAT_H_
/***************************************************************************
 * FAT Object
 ***************************************************************************/
extern Device dev_fs;
static FatFS *fs=NULL;

int mount()
{
	return dev_fs.init(&dev_fs);
	return 0;
}
#endif
/***************************************************************************
 * Generic device functions
 ***************************************************************************/
Semaphore *vfs_mutex;

/* get_file
 *   returns the file object associated to fd, NULL if fd is not opened
 */
static FileObject *get_file(int fd)
{
	if (fd < 0 || fd >= MAX_OPENED_FDS)
		return NULL;
	return opened_fds[fd];
}

/* open
 *   returns a file descriptor for path name
 */
int open(char *path, int flags)
{
	int fd;
	Device *dev;
	FileObject *f;

	if (!path)
		return -1;

	sem_p(vfs_mutex);
	/* first free file descriptor */
	for (fd = 0; fd < MAX_OPENED_FDS && opened_fds[fd]; fd++);
	if (fd == MAX_OPENED_FDS)
		goto err;

	dev = dev_lookup(path);
	if (!dev || !dev->open)
		goto err;

	f = (FileObject *)os_alloc(sizeof(FileObject));
	if (!f)
		goto err;
	f->name = strdup(path);
	f->flags = (unsigned int)flags;
	f->offset = 0;
	f->dev = dev;

	/* the driver checks the flags and the access rights */
	if (!f->name || !dev->open(f)) {
		os_free(f->name);
		os_free(f);
		goto err;
	}

	opened_fds[fd] = f;
	sem_v(vfs_mutex);
	return fd;

err:
	sem_v(vfs_mutex);
	return -1;
}

/* close
 *   close the file descriptor
 */
int close(int fd)
{
	FileObject *f;

	sem_p(vfs_mutex);
	f = get_file(fd);
	if (!f) {
		sem_v(vfs_mutex);
		return -1;
	}
	if (f->dev->close)
		f->dev->close(f);
	opened_fds[fd] = NULL;
	sem_v(vfs_mutex);

	os_free(f->name);
	os_free(f);
    return 0;
}

/* read
 *   read len bytes from fd to buf, returns actually read bytes
 *   (the vfs mutex is not held: a driver may block, e.g. waiting for a button)
 */
int read(int fd, void *buf, size_t len)
{
	FileObject *f = get_file(fd);

	if (!f || !buf || !(f->flags & O_READ) || !f->dev->read)
		return -1;
	return f->dev->read(f, buf, len);
}

/* write
 *   write len bytes from buf to fd, returns actually written bytes
 */
int write(int fd, void *buf, size_t len)
{
	FileObject *f = get_file(fd);

	if (!f || !buf || !(f->flags & O_WRITE) || !f->dev->write)
		return -1;
	return f->dev->write(f, buf, len);
}

/* ioctl
 *   set/get parameter for fd
 */
int ioctl(int fd, int op, void** data)
{
	FileObject *f = get_file(fd);

	if (!f || !f->dev->ioctl)
		return -1;
	return f->dev->ioctl(f, op, data);
}

/* lseek
 *   set the offset in fd
 */
int lseek(int fd, unsigned int offset)
{
	FileObject *f = get_file(fd);

	if (!f)
		return -1;
	f->offset = offset;
	return (int)offset;
}

#ifdef _FAT_H_
/***************************************************************************
 * Directory handling functions
 ***************************************************************************/
int dev_fs_next_dir(DIR *dir);

int readdir(int fd, DIR **dir)
{
	FileObject *f=opened_fds[fd];
	
	if (f) {
		if (f->flags & F_IS_ROOTDIR) {
			f->flags &=~F_IS_ROOTDIR;
			strcpy(f->dir->entry, "dev");
			f->dir->entry_isdir=1;
			f->dir->entry_size=0;
			*dir=f->dir;
			return 0;
		} else if (f->flags & F_IS_DEVDIR) {
			if (device_table[f->offset]) {
				strcpy(f->dir->entry, device_table[f->offset]->name);
				f->dir->entry_isdir=0;
				f->dir->entry_size=0;
				*dir=f->dir;
				f->offset++;
				return 0;
			}
		} else if ((f->flags & F_IS_DIR) && dev_fs_next_dir(f->dir)) {
			*dir=f->dir;
			return 0;
		}
	}
	return -1;
}
#endif
