#include "del.h"
#include "key.h"
#include "leaf.h"
#include "cly.h"
#include "edit.h"
#include <srutils/srepo/data.h>

struct cly_del_cmd {
	struct cly_cmd         super;
	struct cly_change_path path;
	unsigned int           max_pred;
};

#define cly_del_assert_cmd(_cmd) \
	cly_assert(_cmd); \
	cly_cmd_assert(&(_cmd)->super); \
	cly_change_path_assert(&(_cmd)->path); \
	cly_assert((_cmd)->max_pred); \
	cly_assert((_cmd)->max_pred <= CLY_KEY_PRED_NR); \

struct cly_del_work {
	struct cly_work           super;
	const struct cly_cmd *    cmd;
	struct cly_key_preds *    preds;
};

#define cly_del_assert_work(_wk) \
	cly_assert(_wk); \
	cly_assert_work(&(_wk)->super); \
	cly_cmd_assert((_wk)->cmd); \
	cly_key_assert_preds((_wk)->preds)

/******************************************************************************
 * Yang list key argument
 ******************************************************************************/

static int
cly_del_parse_key_arg(const struct cly_arg * argument,
                      const struct cly_cmd * command,
                      const struct cly_dir * directory __unused,
                      struct cly_context *   context __unused,
                      int                    argc,
                      const char * const     argv[],
                      void *                 data)
{
	cly_assert(argument);
	cly_del_assert_cmd((const struct cly_del_cmd *)command);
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
	                         ((struct cly_del_work *)data)->preds);
}

static void
cly_del_complete_key_arg(const struct cly_arg * argument,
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
	cly_del_assert_cmd((const struct cly_del_cmd *)command);
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argc >= 0);
	cly_match_assert(matches);

	const struct cly_del_cmd * cmd = (const struct cly_del_cmd *)command;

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

static const struct cly_arg_ops cly_del_key_arg_ops = {
	.parse    = cly_del_parse_key_arg,
	.complete = cly_del_complete_key_arg
};

/******************************************************************************
 * List `del' work
 ******************************************************************************/

static int
cly_del_exec_work(struct cly_work * work, struct cly_context * context)
{
	cly_del_assert_work((const struct cly_del_work *)work);
	cly_del_assert_cmd((const struct cly_del_cmd *)
	                   ((const struct cly_del_work *)work)->cmd);
	cly_assert_context(context);

	const struct cly_del_work * wk = (const struct cly_del_work *)work;
	const struct cly_del_cmd *  cmd = (const struct cly_del_cmd *)wk->cmd;

	if (cly_edit_ison(context)) {
		int ret;

		ret = cly_change_exec_del(&cmd->path,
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
cly_del_release_work(struct cly_work * work)
{
	cly_del_assert_work((struct cly_del_work *)work);

	cly_key_destroy_preds(((struct cly_del_work *)work)->preds);
}

static const struct cly_work_ops cly_del_work_list_ops = {
	.exec    = cly_del_exec_work,
	.release = cly_del_release_work
};

static struct cly_del_work *
cly_del_create_work(unsigned int pred_nr, const struct cly_cmd * command)
{
	cly_assert(pred_nr);
	cly_assert(pred_nr <= CLY_KEY_PRED_NR);
	cly_cmd_assert(command);

	struct cly_del_work * wk;

	wk = (struct cly_del_work *)
	     cly_create_work(sizeof(*wk), &cly_del_work_list_ops);
	cly_assert(wk);

	wk->cmd = command;

	wk->preds = cly_key_create_preds(pred_nr);
	cly_assert(wk->preds);

	return wk;
}

static inline void
cly_del_destroy_work(struct cly_del_work * work)
{
	cly_destroy_work((struct cly_work *)work);
}

/******************************************************************************
 * List `del' command
 ******************************************************************************/

static int
cly_del_parse_cmd(const struct cly_cmd * command,
                  const struct cly_dir * directory,
                  struct cly_context *   context,
                  int                    argc,
                  const char * const     argv[])
{
	cly_del_assert_cmd((const struct cly_del_cmd *)command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argv);

	struct cly_del_work * wk;
	int                   ret;

	/* Cannot fail. */
	wk = cly_del_create_work(
		((const struct cly_del_cmd *)command)->max_pred,
		command);

	ret = cly_cmd_parse_args(command, directory, context, argc, argv, wk);
	if (ret < 0)
		goto destroy;

	cly_assert(ret == argc);

	if (!cly_key_preds_full(wk->preds)) {
		cly_cmd_talk(command, "missing key argument(s)");
		ret = -EINVAL;
		goto destroy;
	}

	ret = cly_sched_work(context, (struct cly_work *)wk);
	if (ret) {
		cly_cmd_talk(command, "cannot schedule work");
		goto destroy;
	}

	return argc;

destroy:
	cly_del_destroy_work(wk);

	return ret;
}

static void
cly_del_complete_args(const struct cly_cmd * command,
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
cly_del_fini_cmd(struct cly_cmd * command)
{
	cly_cmd_assert(command);
	cly_change_path_assert(&((struct cly_del_cmd *)command)->path);

	cly_change_path_fini(&((struct cly_del_cmd *)command)->path);
}

static const struct cly_cmd_ops cly_del_cmd_ops = {
	.parse    = cly_del_parse_cmd,
	.complete = cly_del_complete_args,
	.fini     = cly_del_fini_cmd
};

static int
cly_del_create_cmd(struct cly_del_cmd **    command,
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

	struct cly_del_cmd * cmd;
	int                  ret;

	/*
	 * No need to check for returned code since cly_cmd_create() cannot fail
	 * with a command name validated thanks to cly_cmd_name_isok().
	 */
	cly_cmd_sized_create((struct cly_cmd **)&cmd,
	                     sizeof(*cmd),
	                     name,
	                     &cly_del_cmd_ops);

	ret = cly_key_createn_add_args((struct cly_cmd *)cmd,
	                               &cly_del_key_arg_ops,
	                               &cmd->path,
	                               node);
	cly_assert(ret);
	if (ret < 0)
		goto destroy;

	cmd->max_pred = (unsigned int)ret;

	cly_dir_add_cmd(directory, (struct cly_cmd *)cmd);
	*command = cmd;

	return 0;

destroy:
	cly_cmd_destroy((struct cly_cmd *)cmd);

	return (ret == -ENOENT) ? 0 : ret;
}

int
cly_del_make_cmd(struct cly_dir *         directory,
                 const struct lysc_node * node,
                 const char *             name)
{
	cly_dir_assert(directory);
	cly_assert(node);
	cly_assert(cly_node_is_list_entry(node));
	cly_assert(!(srepo_sch_status_flags(node) &
	             (LYS_STATUS_OBSLT | LYS_STATUS_DEPRC)));
	cly_assert(name);

	struct cly_del_cmd * cmd;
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

	return cly_del_create_cmd(&cmd,
	                          directory,
	                          node,
	                          name,
	                          cly_filter_config_leaf);

err:
	cly_scn_err(node, "cannot create del command '%s': %s", name, msg);

	return err;
}
