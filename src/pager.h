#ifndef _CLY_PAGER_H
#define _CLY_PAGER_H

#include "common.h"
#include <sys/types.h>

struct cly_pager {
	int   fd;
	pid_t pid;
};

static inline __cly_nonull(1)
int
cly_pager_input(const struct cly_pager * pager)
{
	cly_assert(pager);
	cly_assert(pager->fd >= 0);
	cly_assert(pager->pid > 0);

	return pager->fd;
}

extern int
cly_pager_open(struct cly_pager * pager)
	__cly_nonull(1);

extern void
cly_pager_close(const struct cly_pager * pager)
	__cly_nonull(1);

#endif /* _CLY_PAGER_H */
