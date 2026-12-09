#ifndef _CLY_KEY_H
#define _CLY_KEY_H

#include "change.h"

struct cly_arg;
struct cly_cmd;
struct cly_dir;
struct cly_context;
struct cly_match;
struct cly_arg_ops;
struct lysc_node;

struct cly_key {
	const struct lysc_node * scn;
	const char *             val;
};

#define cly_key_assert(_key) \
	cly_assert(_key); \
	cly_assert((_key)->scn); \
	cly_assert((_key)->val)

struct cly_key_preds {
	unsigned int   cnt;
	unsigned int   nr;
	struct cly_key keys[];
};

#define CLY_KEY_PRED_NR \
	(CLY_CHANGE_PATH_MAX / SREPO_XPATH_NODE_SIZE)
#if CLY_KEY_PRED_NR < 1
#error Invalid maximum number of predicates !
#endif /* CLY_KEY_PRED_NR < 1 */

#define cly_key_assert_preds(_preds) \
	cly_assert(_preds); \
	cly_assert((_preds)->nr <= CLY_KEY_PRED_NR); \
	cly_assert((_preds)->cnt <= (_preds)->nr)

#if defined(CONFIG_CLY_ASSERT)

static inline __cly_nonull(1)
unsigned int
cly_key_preds_count(const struct cly_key_preds * predicates)
{
	cly_key_assert_preds(predicates);

	return predicates->cnt;
}

#endif /* defined(CONFIG_CLY_ASSERT) */

static inline __cly_nonull(1)
bool
cly_key_preds_full(const struct cly_key_preds * predicates)
{
	cly_key_assert_preds(predicates);

	return predicates->cnt == predicates->nr;
}

static inline __cly_nonull(1)
const struct cly_key *
cly_key_peek_pred(const struct cly_key_preds * predicates,
                  unsigned int                 index)
{
	cly_key_assert_preds(predicates);
	cly_assert(index <= predicates->cnt);

	if (index < predicates->cnt) {
		cly_key_assert(&predicates->keys[index]);

		return &predicates->keys[index];
	}

	return NULL;
}

extern struct cly_key_preds *
cly_key_create_preds(unsigned int nr)
	__warn_result;

extern void
cly_key_destroy_preds(struct cly_key_preds * predicates)
	__cly_nonull(1);

extern int
cly_key_parse_arg(const struct cly_arg * argument,
                  const struct cly_cmd * command,
                  int                    argc __unused,
                  const char * const     argv[],
                  struct cly_key_preds * predicates)
	__cly_nonull(1, 2, 4, 5) __warn_result;

extern void
cly_key_complete_arg(const struct cly_arg * argument,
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
cly_key_createn_add_args(struct cly_cmd *           command,
                         const struct cly_arg_ops * opers,
                         struct cly_change_path *   path,
                         const struct lysc_node *   node)
	__cly_nonull(1, 2, 3, 4);

#endif /* _CLY_KEY_H */
