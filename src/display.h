#ifndef _CLY_DISPLAY_H
#define _CLY_DISPLAY_H

#include "common.h"
#include <sys/types.h>

enum cly_display_mode {
	CLY_RAW_DISP_MODE   = 0,
	CLY_PAGED_DISP_MODE,
	CLY_DISP_MODE_NR,
};

#define cly_display_assert_mode(_mode) \
	cly_assert((_mode) >= 0); \
	cly_assert((_mode) <= CLY_DISP_MODE_NR)

struct cly_pager {
	int   fd;
	pid_t pid;
};

#define cly_pager_assert(_pager) \
	cly_assert(_pager); \
	cly_assert((_pager)->fd >= 0); \
	cly_assert((_pager)->pid > 0)

struct cly_display_stdio {
	enum cly_display_mode mode;
	struct cly_pager      pager;
	FILE *                out;
};

#define cly_display_assert_stdio(_disp) \
	cly_assert(_disp); \
	cly_display_assert_mode((_disp)->mode); \
	cly_pager_assert(&(_disp)->pager); \
	cly_assert((_disp)->out)

static inline __cly_nonull(1) __warn_result
FILE *
cly_display_stdio_input(const struct cly_display_stdio * display)
{
	cly_display_assert_stdio(display);

	return display->out;
}

struct cly_cmd;

extern int
cly_display_open_stdio(struct cly_display_stdio * display,
                       enum cly_display_mode      mode,
                       const char *               terminal,
                       const struct cly_cmd *     command)
	__cly_nonull(1, 3, 4) __warn_result;


extern void
cly_display_close_stdio(struct cly_display_stdio * display)
	__cly_nonull(1);

struct ly_out;

struct cly_display_srepo {
	enum cly_display_mode mode;
	struct cly_pager      pager;
	struct ly_out *       out;
};

#define cly_display_assert_srepo(_disp) \
	cly_assert(_disp); \
	cly_display_assert_mode((_disp)->mode); \
	cly_pager_assert(&(_disp)->pager); \
	cly_assert((_disp)->out)

static inline __cly_nonull(1) __warn_result
struct ly_out *
cly_display_srepo_input(const struct cly_display_srepo * display)
{
	cly_display_assert_srepo(display);

	return display->out;
}

extern int
cly_display_open_srepo(struct cly_display_srepo * display,
                       enum cly_display_mode      mode,
                       const char *               terminal,
                       const struct cly_cmd *     command)
	__cly_nonull(1, 3, 4) __warn_result;

extern void
cly_display_close_srepo(struct cly_display_srepo * display)
	__cly_nonull(1);

#endif /* _CLY_DISPLAY_H */
