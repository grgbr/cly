#include "set.h"
#include "key.h"
#include "leaf.h"
#include "cly.h"
#include "edit.h"
#include <srutils/srepo/data.h>

struct cly_set_cmd {
	struct cly_cmd super;
	char *         path;
	size_t         len;
	unsigned int   max_chg;
};

#define cly_set_assert_cmd(_cmd) \
	cly_assert(_cmd); \
	cly_cmd_assert(&(_cmd)->super); \
	cly_assert((_cmd)->path); \
	cly_assert((_cmd)->len); \
	cly_assert((_cmd)->len < SREPO_XPATH_SIZE); \
	cly_assert((_cmd)->max_chg); \
	cly_assert((_cmd)->max_chg <= CLY_CHANGE_BATCH_NR)

struct cly_set_work {
	struct cly_work           super;
	const struct cly_cmd *    cmd;
	struct cly_change_batch * changes;
};

#define cly_set_assert_work(_wk) \
	cly_assert(_wk); \
	cly_assert_work(&(_wk)->super); \
	cly_cmd_assert((_wk)->cmd); \
	cly_change_assert_batch((_wk)->changes)

struct cly_set_list_cmd {
	struct cly_cmd         super;
	struct cly_change_path path;
	unsigned int           max_pred;
	unsigned int           max_chg;
};

#define cly_set_assert_list_cmd(_cmd) \
	cly_assert(_cmd); \
	cly_cmd_assert(&(_cmd)->super); \
	cly_change_path_assert(&(_cmd)->path); \
	cly_assert((_cmd)->max_pred); \
	cly_assert((_cmd)->max_pred <= CLY_KEY_PRED_NR); \
	cly_assert((_cmd)->max_chg); \
	cly_assert((_cmd)->max_chg <= CLY_CHANGE_BATCH_NR)

struct cly_set_list_work {
	struct cly_set_work    super;
	struct cly_key_preds * preds;
};

#define cly_set_assert_list_work(_wk) \
	cly_assert(_wk); \
	cly_set_assert_work(&(_wk)->super); \
	cly_key_assert_preds((_wk)->preds)

/******************************************************************************
 * Set commands work
 ******************************************************************************/

static inline void
cly_set_release_work(struct cly_work * work)
{
	cly_set_assert_work((struct cly_set_work *)work);

	cly_change_destroy_batch(((struct cly_set_work *)work)->changes);
}

static int
cly_set_exec_work(struct cly_work * work, struct cly_context * context)
{
	cly_set_assert_work((const struct cly_set_work *)work);
	cly_set_assert_cmd((const struct cly_set_cmd *)
	                   ((const struct cly_set_work *)work)->cmd);
	cly_assert_context(context);

	const struct cly_set_work * wk = (const struct cly_set_work *)work;
	const struct cly_set_cmd *  cmd = (const struct cly_set_cmd *)wk->cmd;

	if (cly_edit_ison(context)) {
		int ret;

		ret = cly_change_exec_batch(wk->changes,
		                            cmd->path,
		                            cmd->len,
		                            cly_cand_session(context),
		                            wk->cmd);
		if (!ret)
			cly_alter_edit(context);

		return ret;
	}

	cly_cmd_talk(wk->cmd, "no ongoing edition");

	return -EPERM;
}

static const struct cly_work_ops cly_set_work_ops = {
	.exec    = cly_set_exec_work,
	.release = cly_set_release_work
};

static struct cly_set_work *
cly_set_create_work(unsigned int                nr,
                    const struct cly_cmd *      command)
{
	cly_assert(nr);
	cly_assert(nr <= CLY_CHANGE_BATCH_NR);
	cly_cmd_assert(command);

	struct cly_set_work * wk;

	wk = (struct cly_set_work *)
	     cly_create_work(sizeof(*wk), &cly_set_work_ops);
	cly_assert(wk);

	wk->cmd = command;

	wk->changes = cly_change_create_batch(nr);
	cly_assert(wk->changes);

	return wk;
}

static inline void
cly_set_destroy_work(struct cly_set_work * work)
{
	cly_destroy_work(&work->super);
}

/******************************************************************************
 * Yang leaf parameter argument
 ******************************************************************************/

static int
cly_set_parse_leaf_parm(const struct cly_arg * argument,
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
	                           ((struct cly_set_work *)data)->changes);
}

static const struct cly_arg_ops cly_set_leaf_parm_ops = {
	.parse    = cly_set_parse_leaf_parm,
	.complete = cly_leaf_complete_parm
};

/******************************************************************************
 * Basic `set' command
 ******************************************************************************/

static int
cly_set_parse_cmd(const struct cly_cmd * command,
                  const struct cly_dir * directory,
                  struct cly_context *   context,
                  int                    argc,
                  const char * const     argv[])
{
	cly_set_assert_cmd((const struct cly_set_cmd *)command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argv);

	struct cly_set_work * wk;
	int                   ret;

	/* Cannot fail. */
	wk = (struct cly_set_work *)
	     cly_set_create_work(((const struct cly_set_cmd *)command)->max_chg,
	                         command);

	ret = cly_cmd_parse_args(command, directory, context, argc, argv, wk);
	if (ret < 0)
		goto destroy;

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
	cly_set_destroy_work(wk);

	return ret;
}

static void
cly_set_fini_cmd(struct cly_cmd * command)
{
	cly_cmd_assert(command);
	cly_assert(((struct cly_set_cmd *)command)->path);
	cly_assert(((struct cly_set_cmd *)command)->len);
	cly_assert(((struct cly_set_cmd *)command)->len < SREPO_XPATH_SIZE);

	srepo_free(((struct cly_set_cmd *)command)->path);
}

static const struct cly_cmd_ops cly_set_cmd_ops = {
	.parse    = cly_set_parse_cmd,
	.complete = cly_edit_complete_args,
	.fini     = cly_set_fini_cmd
};

static int
cly_set_createn_add_parms(struct cly_cmd *         command,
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
				&cly_set_leaf_parm_ops,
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
cly_set_create_cmd(struct cly_set_cmd **    command,
                   struct cly_dir *         directory,
                   const struct lysc_node * node,
                   const char *             name,
                   cly_filter_node_fn *     filter)
{
	cly_assert(command);
	cly_dir_assert(directory);
	cly_assert(node);
	cly_assert(srepo_sch_node_type(node) == LYS_CONTAINER);
	cly_assert(cly_cmd_name_isok(name));
	cly_assert(filter);

	struct cly_set_cmd * cmd;
	int                  ret;

	/*
	 * No need to check for returned code since cly_cmd_create() cannot fail
	 * with a command name validated thanks to cly_cmd_name_isok().
	 */
	cly_cmd_sized_create((struct cly_cmd **)&cmd,
	                     sizeof(*cmd),
	                     name,
	                     &cly_set_cmd_ops);

	cmd->path = srepo_sch_node_path(node);
	cly_assert(cmd->path);
	cmd->len = srepo_xpath_validate(cmd->path);
	cly_assert(cmd->len);
	cly_assert(cmd->len <= SREPO_XPATH_SIZE);
	if (cmd->len == SREPO_XPATH_SIZE) {
		cly_scn_err(node,
		            "cannot create set command '%s': "
		            "schema path too long",
		            name);
		ret = -EINVAL;
		goto destroy;
	}

	ret = cly_set_createn_add_parms((struct cly_cmd *)cmd, node, filter);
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
cly_set_make_cmd(struct cly_dir *         directory,
                 const struct lysc_node * container,
                 const char *             name)
{
	cly_dir_assert(directory);
	cly_assert(container);
	cly_assert(srepo_sch_node_type(container) == LYS_CONTAINER);
	cly_assert(!(srepo_sch_status_flags(container) &
	             (LYS_STATUS_OBSLT | LYS_STATUS_DEPRC)));
	cly_assert(name);

	struct cly_set_cmd * cmd;
	const char *         msg __unused;
	int                  err;

	if (srepo_sch_conf_flags(container) != LYS_CONFIG_W)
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

	return cly_set_create_cmd(&cmd,
	                          directory,
	                          container,
	                          name,
	                          cly_filter_config_leaf);

err:
	cly_scn_err(container, "cannot create set command '%s': %s", name, msg);

	return err;
}

/******************************************************************************
 * Yang list key argument
 ******************************************************************************/

static int
cly_set_parse_key_arg(const struct cly_arg * argument,
                      const struct cly_cmd * command,
                      const struct cly_dir * directory __unused,
                      struct cly_context *   context __unused,
                      int                    argc,
                      const char * const     argv[],
                      void *                 data)
{
	cly_assert(argument);
	cly_set_assert_list_cmd((const struct cly_set_list_cmd *)command);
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
	                         ((struct cly_set_list_work *)data)->preds);
}

static void
cly_set_complete_key_arg(const struct cly_arg * argument,
                         const struct cly_cmd * command,
                         const struct cly_dir * directory,
                         struct cly_context *   context,
                         const char *           word,
                         size_t                 length,
                         int                    argc,
                         const char * const     argv[],
                         struct cly_match *     matches)
{
	cly_assert(argument);
	cly_set_assert_list_cmd((const struct cly_set_list_cmd *)command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argc >= 0);
	cly_match_assert(matches);

	const struct cly_set_list_cmd * cmd = (const struct cly_set_list_cmd *)
	                                      command;

	if ((unsigned int)argc < cmd->max_pred)
		cly_key_complete_arg(argument,
		                     command,
		                     directory,
		                     context,
		                     word,
		                     length,
		                     argc,
		                     argv,
		                     matches);
}

static const struct cly_arg_ops cly_set_key_arg_ops = {
	.parse    = cly_set_parse_key_arg,
	.complete = cly_set_complete_key_arg
};

/******************************************************************************
 * List `set' work
 ******************************************************************************/

static int
cly_set_exec_list_work(struct cly_work * work, struct cly_context * context)
{
	cly_set_assert_work((const struct cly_set_work *)work);
	cly_set_assert_list_cmd((const struct cly_set_list_cmd *)
	                        ((const struct cly_set_work *)work)->cmd);
	cly_assert_context(context);

	const struct cly_set_list_work * wk = (const struct cly_set_list_work *)
	                                      work;
	const struct cly_set_list_cmd *  cmd = (const struct cly_set_list_cmd *)
	                                       wk->super.cmd;

	if (cly_edit_ison(context)) {
		int ret;

		ret = cly_change_exec_setlist_batch(wk->super.changes,
		                                    &cmd->path,
		                                    wk->preds,
		                                    cly_cand_session(context),
		                                    wk->super.cmd);
		if (!ret)
			cly_alter_edit(context);

		return ret;
	}

	cly_cmd_talk(wk->super.cmd, "no ongoing edition");

	return -EPERM;
}

static inline void
cly_set_release_list_work(struct cly_work * work)
{
	cly_set_assert_list_work((struct cly_set_list_work *)work);

	cly_key_destroy_preds(((struct cly_set_list_work *)work)->preds);
	cly_set_release_work(work);
}

static const struct cly_work_ops cly_set_work_list_ops = {
	.exec    = cly_set_exec_list_work,
	.release = cly_set_release_list_work
};

static struct cly_set_list_work *
cly_set_create_list_work(unsigned int           pred_nr,
                         unsigned int           change_nr,
                         const struct cly_cmd * command)
{
	cly_assert(pred_nr);
	cly_assert(pred_nr <= CLY_KEY_PRED_NR);
	cly_assert(change_nr);
	cly_assert(change_nr <= CLY_CHANGE_BATCH_NR);
	cly_cmd_assert(command);

	struct cly_set_list_work * wk;

	wk = (struct cly_set_list_work *)
	     cly_create_work(sizeof(*wk), &cly_set_work_list_ops);
	cly_assert(wk);

	wk->super.cmd = command;

	wk->super.changes = cly_change_create_batch(change_nr);
	cly_assert(wk->super.changes);

	wk->preds = cly_key_create_preds(pred_nr);
	cly_assert(wk->preds);

	return wk;
}

static inline void
cly_set_destroy_list_work(struct cly_set_list_work * work)
{
	cly_destroy_work((struct cly_work *)work);
}

/******************************************************************************
 * List `set' command
 ******************************************************************************/

static int
cly_set_parse_list_cmd(const struct cly_cmd * command,
                       const struct cly_dir * directory,
                       struct cly_context *   context,
                       int                    argc,
                       const char * const     argv[])
{
	cly_set_assert_list_cmd((const struct cly_set_list_cmd *)command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argv);

	struct cly_set_list_work * wk;
	int                        ret;

	/* Cannot fail. */
	wk = cly_set_create_list_work(
		((const struct cly_set_list_cmd *)command)->max_pred,
		((const struct cly_set_list_cmd *)command)->max_chg,
		command);

	ret = cly_cmd_parse_args(command, directory, context, argc, argv, wk);
	if (ret < 0)
		goto destroy;

	if (!cly_key_preds_full(wk->preds)) {
		cly_cmd_talk(command, "missing key argument(s)");
		ret = -EINVAL;
		goto destroy;
	}

	if (cly_change_batch_empty(wk->super.changes)) {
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
	cly_set_destroy_list_work(wk);

	return ret;
}

static void
cly_set_fini_list_cmd(struct cly_cmd * command)
{
	cly_cmd_assert(&((struct cly_set_list_cmd *)command)->super);
	cly_change_path_assert(&((struct cly_set_list_cmd *)command)->path);

	cly_change_path_fini(&((struct cly_set_list_cmd *)command)->path);
}

static void
cly_set_complete_list_args(const struct cly_cmd * command,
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

static const struct cly_cmd_ops cly_set_cmd_list_ops = {
	.parse    = cly_set_parse_list_cmd,
	.complete = cly_set_complete_list_args,
	.fini     = cly_set_fini_list_cmd
};

static int
cly_set_create_list_cmd(struct cly_set_list_cmd ** command,
                        struct cly_dir *           directory,
                        const struct lysc_node *   node,
                        const char *               name,
                        cly_filter_node_fn *       filter)
{
	cly_assert(command);
	cly_dir_assert(directory);
	cly_assert(node);
	cly_assert((srepo_sch_node_type(node) == LYS_CONTAINER) ||
	           (srepo_sch_node_type(node) == LYS_LIST));
	cly_assert(cly_cmd_name_isok(name));
	cly_assert(filter);

	struct cly_set_list_cmd * cmd;
	int                       ret;

	/*
	 * No need to check for returned code since cly_cmd_create() cannot fail
	 * with a command name validated thanks to cly_cmd_name_isok().
	 */
	cly_cmd_sized_create((struct cly_cmd **)&cmd,
	                     sizeof(*cmd),
	                     name,
	                     &cly_set_cmd_list_ops);

	ret = cly_key_createn_add_args((struct cly_cmd *)cmd,
	                               &cly_set_key_arg_ops,
	                               &cmd->path,
	                               node);
	cly_assert(ret);
	if (ret < 0)
		goto destroy;

	cmd->max_pred = (unsigned int)ret;

	ret = cly_set_createn_add_parms((struct cly_cmd *)cmd, node, filter);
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
cly_set_make_list_cmd(struct cly_dir *         directory,
                      const struct lysc_node * node,
                      const char *             name)
{
	cly_dir_assert(directory);
	cly_assert(node);
	cly_assert(cly_node_is_list_entry(node));
	cly_assert(!(srepo_sch_status_flags(node) &
	             (LYS_STATUS_OBSLT | LYS_STATUS_DEPRC)));
	cly_assert(name);

	struct cly_set_list_cmd * cmd;
	const char *              msg __unused;
	int                       err;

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

	return cly_set_create_list_cmd(&cmd,
	                               directory,
	                               node,
	                               name,
	                               cly_filter_config_leaf);

err:
	cly_scn_err(node, "cannot create set command '%s': %s", name, msg);

	return err;
}
