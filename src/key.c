#include "key.h"
#include "arg.h"
#include "match.h"
#include "cmd.h"
#include "cly.h"
#include <srutils/srepo/data.h>

/******************************************************************************
 * Key (x)path predicates handling.
 ******************************************************************************/

static int
cly_key_push_pred(struct cly_key_preds *   predicates,
                  const struct lysc_node * node,
                  const char *             value)
{
	cly_key_assert_preds(predicates);
	cly_assert(predicates->cnt < predicates->nr);
	cly_assert(node);
	cly_assert(value);

	struct cly_key * key;
	unsigned int     k;

	for (k = 0; k < predicates->cnt; k++) {
		if (predicates->keys[k].scn == node)
			return -EEXIST;
	}

	cly_assert(k == predicates->cnt);
	predicates->cnt = k + 1;

	key = &predicates->keys[k];
	key->scn = node;
	key->val = value;

	return 0;
}

struct cly_key_preds *
cly_key_create_preds(unsigned int nr)
{
	cly_assert(nr);
	cly_assert(nr <= CLY_KEY_PRED_NR);

	struct cly_key_preds * preds;

	preds = cly_malloc(sizeof(*preds) + (nr * sizeof(preds->keys[0])));
	cly_assert(preds);

	preds->cnt = 0;
	preds->nr = nr;

	return preds;
}

void
cly_key_destroy_preds(struct cly_key_preds * predicates)
{
	cly_key_assert_preds(predicates);

	cly_free(predicates);
}

/******************************************************************************
 * Key argument handling.
 ******************************************************************************/

struct cly_key_arg {
	struct cly_arg                super;
	const struct lysc_node_leaf * leaf;
};

#define cly_key_assert_arg(_key) \
	cly_assert(_key); \
	cly_arg_assert(&(_key)->super); \
	cly_assert((_key)->leaf); \
	cly_assert(srepo_sch_is_key((const struct lysc_node *)((_key)->leaf)))

int
cly_key_parse_arg(const struct cly_arg * argument,
                  const struct cly_cmd * command,
                  int                    argc __unused,
                  const char * const     argv[],
                  struct cly_key_preds * predicates)
{
	cly_key_assert_arg((const struct cly_key_arg *)argument);
	cly_cmd_assert(command);
	cly_assert(argc >= 1);
	cly_assert(argv);
	cly_assert(argv[0]);
	cly_assert(strnlen(argv[0], CLY_ARG_MAX) < CLY_ARG_MAX);

	const struct cly_key_arg * key = (const struct cly_key_arg *)argument;
	const char *               str = argv[0];
	ssize_t                    len;

	if (cly_key_preds_full(predicates)) {
		cly_cmd_talk(command, "too many key arguments");
		return -E2BIG;
	}

#warning Implement key value help and display it in case of error
	len = srepo_xpath_validate_key(str);
	cly_assert(len);
	if (len < 0) {
		/*
		 * As stated into section 7.8.2 `The list's "key" Statement' of
		 * RFC 7950, all key values MUST be present when specifying a
		 * configuration list entry.
		 * In addition, `default' and `mandatory' YANG statements are
		 * ignored when specified within list key definitions.
		 */
		cly_cmd_talk(command,
		             "'%s': invalid %s key value: %s",
		             str,
		             srepo_sch_node_name((const struct lysc_node *)
		                                 key->leaf),
		             strerror(-(int)len));
		return (int)len;
	}
	else {
		sr_error_t err;
		int        ret;

		err = srepo_sch_validate_value((const struct lysc_node *)
		                               key->leaf,
		                               NULL,
		                               str,
		                               (size_t)len,
		                               NULL);
		if ((err != SR_ERR_OK) && (err != SR_ERR_VALIDATION_FAILED)) {
			cly_cmd_talk(command,
				"'%s': invalid %s key value",
				str,
				srepo_sch_node_name(
					(const struct lysc_node *)key->leaf));
			return -EINVAL;
		}

		ret = cly_key_push_pred(predicates,
		                        (const struct lysc_node *)key->leaf,
		                        str);
		if (ret) {
			cly_assert(ret == -EEXIST);
			cly_cmd_talk(
				command,
				"duplicate %s key value",
				srepo_sch_node_name(
					(const struct lysc_node *)key->leaf));
			return -EEXIST;
		}
	}

	return 1;
}

struct cly_key_arg_compl {
	const char *       word;
	size_t             len;
	struct cly_match * matches;
};

#define cly_key_assert_arg_compl(_compl) \
	cly_assert(_compl); \
	cly_assert(!(_compl)->len || (_compl)->word); \
	cly_match_assert((_compl)->matches)

static sr_error_t
cly_key_process_arg_compl(sr_session_ctx_t *      session __unused,
                          const char *            path __unused,
                          const struct lyd_node * entry,
                          void *                  data)
{
	cly_assert(session);
	cly_assert(path);
	cly_assert(entry);
	cly_key_assert_arg_compl((const struct cly_key_arg_compl *)data);

	const struct cly_key_arg_compl * compl = data;
	const char *                     val = srepo_dat_node_as_str(entry);
	size_t                           len = val ? strlen(val) : 0;

	if (compl->len <= len) {
		if (!compl->len || !memcmp(compl->word, val, compl->len)) {
			char * v = cly_strdup(val);

			/*
			 * Give ownership of `name' to `matches'. Allocated
			 * string ownership will be transfered from `matches' to
			 * readline(3) by cly_shell_complete().
			 * Readline(3) will free(3) it at completion process
			 * termination time.
			 */
			cly_match_push(compl->matches, v);
		}
	}

	return SR_ERR_OK;
}

static void
cly_key_complete_arg_values(const struct cly_key_arg * key,
                            struct cly_context *       context,
                            const char *               word,
                            size_t                     length,
                            struct cly_match *         matches)
{
	cly_key_assert_arg(key);
	cly_assert_context(context);
	cly_match_assert(matches);

	if (cly_edit_ison(context)) {
		char *                         path;
		const struct cly_key_arg_compl compl = {
			.word    = word,
			.len     = length,
			.matches = matches
		};

		path = srepo_sch_node_path((const struct lysc_node *)key->leaf);
		srepo_dat_loadn_iter(cly_cand_session(context),
		                     path,
		                     1,
		                     0,
		                     cly_key_process_arg_compl,
		                     (void *)&compl);
		srepo_free(path);
	}
}

void
cly_key_complete_arg(const struct cly_arg * argument,
                     const struct cly_cmd * command __unused,
                     const struct cly_dir * directory __unused,
                     struct cly_context *   context,
                     const char *           word,
                     size_t                 length,
                     int                    argc __unused,
                     const char * const     argv[] __unused,
                     struct cly_match *     matches)
{
	cly_key_assert_arg((const struct cly_key_arg *)argument);
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_match_assert(matches);

	const struct cly_key_arg * key = (const struct cly_key_arg *)argument;

	/*
	 * TODO: make sure that this key has not already been completed using
	 * something like cly_arg_parm_already_completed().
	 */
	cly_key_complete_arg_values(key, context, word, length, matches);
}

static void
cly_key_create_arg(struct cly_key_arg **         argument,
                   const struct cly_arg_ops *    opers,
                   const struct lysc_node_leaf * leaf)
{
	cly_assert(argument);
	cly_arg_assert_ops(opers);
	cly_assert(leaf);

	struct cly_key_arg * arg;

	arg = (struct cly_key_arg *)
	      cly_arg_create(sizeof(*arg), opers);
	cly_assert(arg);

	arg->leaf = leaf;

	*argument = arg;
}

static void
cly_key_createn_add_arg(struct cly_key_arg **         argument,
                        const struct cly_arg_ops *    opers,
                        const struct lysc_node_leaf * leaf,
                        struct cly_node *             cmd_or_arg)
{
	cly_assert(argument);
	cly_arg_assert_ops(opers);
	cly_assert(leaf);
	cly_node_assert(cmd_or_arg);

	cly_key_create_arg(argument, opers, leaf);
	cly_node_add_child(cmd_or_arg, *(struct cly_node **)argument);
}

static bool
cly_key_filter_node(const struct lysc_node * node)
{
	cly_assert(node);

	if (srepo_sch_node_type(node) != LYS_LEAF)
		return false;

	if (srepo_sch_conf_flags(node) != LYS_CONFIG_W)
		return false;

	if (srepo_sch_status_flags(node) &
	    (LYS_STATUS_OBSLT | LYS_STATUS_DEPRC))
		return false;

	if (!srepo_sch_is_key(node))
		return false;

	return true;
}

int
cly_key_createn_add_args(struct cly_cmd *           command,
                         const struct cly_arg_ops * opers,
                         struct cly_change_path *   path,
                         const struct lysc_node *   node)
{
	cly_cmd_assert(command);
	cly_arg_assert_ops(opers);
	cly_assert(path);
	cly_assert(node);
	cly_assert((srepo_sch_node_type(node) == LYS_LIST) ||
	           (srepo_sch_node_type(node) == LYS_CONTAINER));

	const struct lysc_node * list;
	unsigned int             n;
	const struct lysc_node * leaf;
	unsigned int             cnt = 0;

	if (cly_change_path_init_from_node(path, node)) {
		cly_scn_debug(node,
		              "'%s' key argument creation ignored: "
		              "unexpected schema node path",
		              command->name);
		return -ENOENT;
	}

	cly_change_path_foreach(path, n, list) {
		if (srepo_sch_node_type(list) == LYS_LIST) {
			srepo_sch_foreach_child(list, leaf) {
				if (cly_key_filter_node(leaf)) {
					struct cly_key_arg * key;

					cly_assert(cnt <= CLY_KEY_PRED_NR);
					if (cnt == CLY_KEY_PRED_NR)
						goto ovrfl;

					cly_key_createn_add_arg(
						&key,
						opers,
						(struct lysc_node_leaf *)leaf,
						(struct cly_node *)command);

					cnt++;
				}
			}
		}
	}
	cly_assert(n);

	if (cnt)
		return (int)cnt;

	return -ENOENT;

ovrfl:
	cly_scn_err(list,
	            "cannot create command '%s': "
	            "too many available schema keys",
	            command->name);

	return -EOVERFLOW;
}
