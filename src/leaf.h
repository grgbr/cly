#ifndef _CLY_LEAF_H
#define _CLY_LEAF_H

#include "arg.h"

struct cly_leaf_parm;
struct lysc_node_leaf;
struct cly_change_batch;

struct cly_leaf_parm {
	struct cly_arg_parm           super;
	const struct lysc_node_leaf * leaf;
};

#define cly_leaf_assert_parm(_parm) \
	cly_assert(_parm); \
	cly_arg_assert_parm(&(_parm)->super); \
	cly_assert((_parm)->leaf)

extern int
cly_leaf_parse_parm(const struct cly_arg *    argument,
                    const struct cly_cmd *    command,
                    int                       argc __unused,
                    const char * const        argv[],
                    struct cly_change_batch * changes)
	__cly_nonull(1, 2, 4, 5) __warn_result;

extern void
cly_leaf_complete_parm(const struct cly_arg * argument,
                       const struct cly_cmd * command __unused,
                       const struct cly_dir * directory __unused,
                       struct cly_context *   context,
                       const char *           word,
                       size_t                 length,
                       int                    argc __unused,
                       const char * const     argv[] __unused,
                       struct cly_match *     matches)
	__cly_nonull(1, 2, 3, 4, 5, 8, 9);

extern int
cly_leaf_createn_add_parm(struct cly_leaf_parm **       parameter,
                          const struct cly_arg_ops *    opers,
                          const struct lysc_node_leaf * leaf,
                          struct cly_node *             cmd_or_arg)
	__cly_nonull(1, 2, 3, 4);

#endif /* _CLY_LEAF_H */
