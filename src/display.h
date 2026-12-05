#ifndef _CLY_DISPLAY_H
#define _CLY_DISPLAY_H

#include "arg.h"
#include <sys/types.h>

enum cly_display_mode {
	CLY_DISPLAY_AUTO_MODE  = 0,
	CLY_DISPLAY_PAGED_MODE,
	CLY_DISPLAY_RAW_MODE,
	CLY_DISPLAY_MODE_NR,
};

#define cly_display_assert_mode(_mode) \
	cly_assert((_mode) >= 0); \
	cly_assert((_mode) < CLY_DISPLAY_MODE_NR)

struct cly_pager {
	int   fd;
	pid_t pid;
};

struct cly_display_stdio {
	enum cly_display_mode mode;
	struct cly_pager      pager;
	FILE *                out;
};

#define cly_display_assert_stdio(_disp) \
	cly_assert(_disp); \
	cly_display_assert_mode((_disp)->mode); \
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

static inline __cly_nonull(1) __warn_result
int
cly_display_match_mode(enum cly_display_mode * current,
                       enum cly_display_mode   mode)
{
	cly_assert(current);
	cly_assert(*current >= 0);
	cly_assert(*current <= CLY_DISPLAY_MODE_NR);
	cly_display_assert_mode(mode);

	if (*current == CLY_DISPLAY_MODE_NR) {
		*current = mode;
		return 0;
	}
	else
		return -EEXIST;
}

#define CLY_DISPLAY_MODE_MATCHER(_matcher, _type, _member, _mode) \
	int \
	_matcher(const struct cly_arg * argument __unused, \
	         const struct cly_cmd * command __unused, \
	         const struct cly_dir * directory __unused, \
	         struct cly_context *   context __unused, \
	         int                    argc __unused, \
	         const char * const     argv[] __unused, \
	         void *                 data) \
	{ \
		cly_assert(data); \
		cly_display_assert_mode(_mode); \
		\
		_type * __match_data = data; \
		\
		return cly_display_match_mode(&__match_data->_member, _mode); \
	}

extern void
cly_display_createn_add_mode_parm(
	struct cly_arg_kword_parm **    parameter,
	const struct cly_arg_kword_term terminals[CLY_DISPLAY_MODE_NR],
	struct cly_node *               cmd_or_arg)
	__cly_nonull(1, 2, 3);

#endif /* _CLY_DISPLAY_H */
