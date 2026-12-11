#include "add.h"
#include "key.h"
#include "leaf.h"
#include "cly.h"
#include "edit.h"
#include <srutils/srepo/data.h>

struct cly_add_cmd {
	struct cly_cmd         super;
	struct cly_change_path path;
	unsigned int           max_pred;
	unsigned int           max_chg;
};

#define cly_add_assert_cmd(_cmd) \
	cly_assert(_cmd); \
	cly_cmd_assert(&(_cmd)->super); \
	cly_change_path_assert(&(_cmd)->path)

struct cly_add_work {
	struct cly_work           super;
	const struct cly_cmd *    cmd;
	struct cly_key_preds *    preds;
	struct cly_change_batch * changes;
};

#define cly_add_assert_work(_wk) \
	cly_assert(_wk); \
	cly_assert_work(&(_wk)->super); \
	cly_cmd_assert((_wk)->cmd); \
	cly_key_assert_preds((_wk)->preds); \
	cly_change_assert_batch((_wk)->changes)

/******************************************************************************
 * Yang list key argument
 ******************************************************************************/

static int
cly_add_parse_key_arg(const struct cly_arg * argument,
                      const struct cly_cmd * command,
                      const struct cly_dir * directory __unused,
                      struct cly_context *   context __unused,
                      int                    argc __unused,
                      const char * const     argv[],
                      void *                 data)
{
	cly_assert(argument);
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argc >= 1);
	cly_assert(argv);
	cly_assert(argv[0]);
	cly_assert(strnlen(argv[0], CLY_ARG_MAX) < CLY_ARG_MAX);

	return cly_key_parse_arg(argument,
	                         command,
	                         argc,
	                         argv,
	                         ((struct cly_add_work *)data)->preds);
}

static const struct cly_arg_ops cly_add_key_arg_ops = {
	.parse    = cly_add_parse_key_arg,
	.complete = cly_key_complete_arg
};

/******************************************************************************
 * Yang leaf parameter argument
 ******************************************************************************/

static int
cly_add_parse_leaf_parm(const struct cly_arg * argument,
                        const struct cly_cmd * command,
                        const struct cly_dir * directory __unused,
                        struct cly_context *   context __unused,
                        int                    argc __unused,
                        const char * const     argv[],
                        void *                 data)
{
	cly_leaf_assert_parm((const struct cly_leaf_parm *)argument);
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argc == 1);
	cly_assert(argv[0]);
	cly_assert(strnlen(argv[0], CLY_ARG_MAX) < CLY_ARG_MAX);

	return cly_leaf_parse_parm(argument,
	                           command,
	                           argc,
	                           argv,
	                           ((struct cly_add_work *)data)->changes);
}

static const struct cly_arg_ops cly_add_leaf_parm_ops = {
	.parse    = cly_add_parse_leaf_parm,
	.complete = cly_leaf_complete_parm
};

/******************************************************************************
 * List `add' work
 ******************************************************************************/

static
sr_error_t
cly_add_exec(const struct cly_change * change,
             sr_session_ctx_t *        session,
             char *                    path,
             size_t                    length,
             const struct cly_cmd *    command)
{
	cly_change_assert(change);
	cly_assert(path);
	cly_assert(length);
	cly_assert(length < SREPO_XPATH_SIZE);
	cly_assert(session);
	cly_assert((srepo_session_dstore(session) == SR_DS_RUNNING) ||
	           (srepo_session_dstore(session) == SR_DS_CANDIDATE));
	cly_cmd_assert(command);

	const char * name;
	size_t       len;
	const char * msg;
	sr_error_t   ret = SR_ERR_INVAL_ARG;

	name = srepo_sch_node_name(change->scn);
	cly_assert(name);
	len = strnlen(name, SREPO_XPATH_NODE_SIZE);
	cly_assert(len);
	cly_assert(len < SREPO_XPATH_NODE_SIZE);
	if ((length + 1 + len) >= SREPO_XPATH_SIZE) {
		msg = "invalid addition path";
		goto err;
	}

	path[length] = '/';
	memcpy(&path[length + 1], name, len);
	path[length + 1 + len] = '\0';

	switch (change->type) {
	case CLY_UPDATE_CHANGE_TYPE:
		cly_assert(srepo_sch_validate_value(change->scn,
		                                    change->val,
		                                    strlen(change->val),
		                                    NULL) == SR_ERR_OK);
		msg = "cannot add value";
		ret = srepo_dat_change_bypath(
			session,
			path,
			change->val,
			NULL,
			SR_EDIT_NON_RECURSIVE);
		break;

	default:
		cly_assert(0);
	}

	if (ret != SR_ERR_OK) {
err:
		cly_cmd_talk(command,
		             "'%s': %s: %s",
		             name,
		             msg,
		             sr_strerror(ret));
	}

	return ret;
}


static int
cly_add_exec_list_batch(const struct cly_change_batch * batch,
                        const struct cly_change_path *  path,
                        const struct cly_key_preds *    predicates,
                        sr_session_ctx_t *              session,
                        const struct cly_cmd *          command)
{
	cly_change_assert_batch(batch);
	cly_assert(batch->cnt);
	cly_change_path_assert(path);
	cly_assert(cly_change_path_count(path));
	cly_key_assert_preds(predicates);
	cly_assert(cly_key_preds_full(predicates));
	cly_assert(session);
	cly_assert((srepo_session_dstore(session) == SR_DS_RUNNING) ||
	           (srepo_session_dstore(session) == SR_DS_CANDIDATE));
	cly_cmd_assert(command);

	char *                    dpth;
	ssize_t                   len;
	const struct cly_change * chg;
	sr_error_t                err;

	len = cly_change_path_make_with_preds(&dpth, path, predicates);
	cly_assert(len);
	if (len < 0) {
		cly_cmd_talk(command,
		             "cannot make addition path: %s",
		             strerror(-(int)len));
		return (int)len;
	}

	cly_change_batch_foreach(batch, chg) {
		err = cly_add_exec(chg, session, dpth, len, command);
		if (err != SR_ERR_OK)
			goto discard;
	}

	err = srepo_apply_changes(session);
	if (err != SR_ERR_OK) {
		cly_cmd_talk(command,
		             "cannot apply addition: %s",
		             sr_strerror(err));
		goto discard;
	}

	cly_free(dpth);

	return 0;

discard:
	srepo_discard_changes(session);
	cly_free(dpth);

	return -EPERM;
}

static int
cly_add_exec_work(struct cly_work * work, struct cly_context * context)
{
	cly_add_assert_work((const struct cly_add_work *)work);
	cly_add_assert_cmd((const struct cly_add_cmd *)
	                   ((const struct cly_add_work *)work)->cmd);
	cly_assert_context(context);

	const struct cly_add_work * wk = (const struct cly_add_work *)work;
	const struct cly_add_cmd *  cmd = (const struct cly_add_cmd *)wk->cmd;

	if (cly_edit_ison(context)) {
		int ret;

		ret = cly_add_exec_batch(wk->changes,
		                         &cmd->path,
		                         wk->preds,
		                         cly_cand_session(context),
		                         wk->cmd);
		if (!ret)
			cly_alter_edit(context);

		return ret;
	}

	cly_cmd_talk(wk->cmd, "no ongoing edition");

	return -EPERM;
}

static inline void
cly_add_release_work(struct cly_work * work)
{
	cly_add_assert_work((struct cly_add_work *)work);

	cly_key_destroy_preds(((struct cly_add_work *)work)->preds);
	cly_change_destroy_batch(((struct cly_add_work *)work)->changes);
}

static const struct cly_work_ops cly_add_work_list_ops = {
	.exec    = cly_add_exec_work,
	.release = cly_add_release_work
};

static struct cly_add_work *
cly_add_create_work(unsigned int           pred_nr,
                    unsigned int           change_nr,
                    const struct cly_cmd * command)
{
	cly_assert(pred_nr);
	cly_assert(pred_nr <= CLY_KEY_PRED_NR);
	cly_assert(change_nr);
	cly_assert(change_nr <= CLY_CHANGE_BATCH_NR);
	cly_cmd_assert(command);

	struct cly_add_work * wk;

	wk = (struct cly_add_work *)
	     cly_create_work(sizeof(*wk), &cly_add_work_list_ops);
	cly_assert(wk);

	wk->cmd = command;

	wk->preds = cly_key_create_preds(pred_nr);
	cly_assert(wk->preds);

	wk->super.changes = cly_change_create_batch(change_nr);
	cly_assert(wk->super.changes);

	return wk;
}

static inline void
cly_add_destroy_work(struct cly_add_work * work)
{
	cly_destroy_work((struct cly_work *)work);
}

/******************************************************************************
 * List `add' command
 ******************************************************************************/

static int
cly_add_parse_cmd(const struct cly_cmd * command,
                  const struct cly_dir * directory,
                  struct cly_context *   context,
                  int                    argc,
                  const char * const     argv[])
{
	cly_add_assert_cmd((const struct cly_add_cmd *)command);
	cly_assert(((const struct cly_add_cmd *)command)->max_pred);
	cly_assert(((const struct cly_add_cmd *)command)->max_chg);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argv);

	struct cly_add_work * wk;
	int                        ret;

	/* Cannot fail. */
	wk = cly_add_create_work(
		((const struct cly_add_cmd *)command)->max_pred,
		((const struct cly_add_cmd *)command)->max_chg,
		command);

	ret = cly_cmd_parse_args(command, directory, context, argc, argv, wk);
	if (ret < 0)
		goto destroy;

	if (!cly_key_preds_full(wk->preds)) {
		cly_cmd_talk(command, "missing key argument(s)");
		ret = -EINVAL;
		goto destroy;
	}

#warning make sure that all mandatory arguments are properly set!!!!!!
	if (cly_change_batch_empty(wk->changes)) {
		cly_cmd_talk(command, "missing parameters(s)");
		ret = -EINVAL;
		goto destroy;
	}

	cly_assert(ret == argc);
	ret = cly_sched_work(context, (struct cly_work *)wk);
	if (ret) {
		cly_cmd_talk(command, "cannot schedule work");
		goto destroy;
	}

	return argc;

destroy:
	cly_add_destroy_work(wk);

	return ret;
}

static void
cly_add_complete_args(const struct cly_cmd * command,
                      const struct cly_dir * directory,
                      struct cly_context *   context,
                      const char *           word,
                      size_t                 length,
                      int                    argc,
                      const char * const     argv[],
                      struct cly_match *     matches)
{
	if (cly_edit_ison(context)) {
		const struct cly_node * arg;
		int                     cnt = 0;

		cly_node_foreach_child(&command->super, arg) {
			if (cnt++ == argc || !arg->next)
				break;
		}

		cly_arg_complete((const struct cly_arg *)arg,
		                 command,
		                 directory,
		                 context,
		                 word,
		                 length,
		                 argc,
		                 argv,
		                 matches);
	}
	else
		cly_shell_compl_talk("no ongoing edition");
}

static void
cly_add_fini_cmd(struct cly_cmd * command)
{
	cly_add_assert_cmd((struct cly_add_cmd *)command);

	cly_change_path_fini(&((struct cly_add_cmd *)command)->path);
}

static const struct cly_cmd_ops cly_add_cmd_ops = {
	.parse    = cly_add_parse_cmd,
	.complete = cly_add_complete_args,
	.fini     = cly_add_fini_cmd
};

static int
cly_add_createn_add_parms(struct cly_cmd *         command,
                          const struct lysc_node * node,
                          cly_filter_node_fn *     filter)
{
	cly_cmd_assert(command);
	cly_assert(node);
	cly_assert((srepo_sch_node_type(node) == LYS_CONTAINER) ||
	           (srepo_sch_node_type(node) == LYS_LIST));
	cly_assert(filter);

	struct cly_arg *         grp;
	const struct lysc_node * scn;
	unsigned int             cnt = 0;
	int                      ret;

	/* Cannot fail. */
	grp = cly_arg_createn_add_choice_group((struct cly_node *)command);

	srepo_sch_foreach_child(node, scn) {
		if ((srepo_sch_node_type(scn) == LYS_LEAF) && filter(scn)) {
			struct cly_leaf_parm * parm;

			cly_assert(cnt <= CLY_CHANGE_BATCH_NR);
			if (cnt == CLY_CHANGE_BATCH_NR) {
				ret = -EOVERFLOW;
				goto err;
			}

			ret = cly_leaf_createn_add_parm(
				&parm,
				&cly_set_parm_ops,
				(const struct lysc_node_leaf *)scn,
				(struct cly_node *)grp);
			if (ret)
				goto err;

			cnt++;
		}
	}

	if (cnt)
		return cnt;

	cly_scn_debug(node,
	              "'%s' set command creation ignored: "
	              "no schema parameter found",
	              command->name);

	return -ENOENT;

err:
	cly_scn_err(node,
	            "cannot create set command '%s': "
	            "invalid schema parameter '%s': %s",
	            command->name,
	            srepo_sch_node_name(scn),
	            strerror(-ret));

	return ret;
}

static int
cly_add_create_cmd(struct cly_add_cmd **    command,
                   struct cly_dir *         directory,
                   const struct lysc_node * node,
                   const char *             name,
                   cly_filter_node_fn *     filter)
{
	cly_assert(command);
	cly_dir_assert(directory);
	cly_assert(node);
	cly_assert((srepo_sch_node_type(node) == LYS_CONTAINER) ||
	           (srepo_sch_node_type(node) == LYS_LIST));
	cly_assert(cly_cmd_name_isok(name));
	cly_assert(filter);

	struct cly_add_cmd * cmd;
	int                  ret;

	/*
	 * No need to check for returned code since cly_cmd_create() cannot fail
	 * with a command name validated thanks to cly_cmd_name_isok().
	 */
	cly_cmd_sized_create((struct cly_cmd **)&cmd,
	                     sizeof(*cmd),
	                     name,
	                     &cly_add_cmd_ops);

	ret = cly_key_createn_add_args((struct cly_cmd *)cmd,
	                               &cly_add_key_arg_ops,
	                               &cmd->path,
	                               node);
	cly_assert(ret);
	if (ret < 0)
		goto destroy;

	cmd->max_pred = (unsigned int)ret;

	ret = cly_add_createn_add_parms((struct cly_cmd *)cmd, node, filter);
	cly_assert(ret);
	if (ret < 0)
		goto destroy;

	cmd->max_chg = (unsigned int)ret;

	cly_dir_add_cmd(directory, (struct cly_cmd *)cmd);
	*command = cmd;

	return 0;

destroy:
	cly_cmd_destroy((struct cly_cmd *)cmd);

	return (ret == -ENOENT) ? 0 : ret;
}

int
cly_add_make_cmd(struct cly_dir *         directory,
                 const struct lysc_node * node,
                 const char *             name)
{
	cly_dir_assert(directory);
	cly_assert(node);
	cly_assert(cly_node_is_list_entry(node));
	cly_assert(!(srepo_sch_status_flags(node) &
	             (LYS_STATUS_OBSLT | LYS_STATUS_DEPRC)));
	cly_assert(name);

	struct cly_add_cmd * cmd;
	const char *         msg __unused;
	int                  err;

	if (srepo_sch_conf_flags(node) != LYS_CONFIG_W)
		return 0;

	if (!cly_cmd_name_isok(name)) {
		msg = "invalid name";
		err = -EINVAL;
		goto err;
	}

	if (cly_dir_find_cmd(directory, name)) {
		msg = "already exists";
		err = -EEXIST;
		goto err;
	}

	return cly_add_create_cmd(&cmd,
	                          directory,
	                          node,
	                          name,
	                          cly_filter_config_leaf);

err:
	cly_scn_err(node, "cannot create add command '%s': %s", name, msg);

	return err;
}
