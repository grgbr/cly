#include "edit.h"
#include "cmd.h"
#include "cly.h"

void
cly_edit_complete_args(const struct cly_cmd * command,
                       const struct cly_dir * directory,
                       struct cly_context *   context,
                       const char *           word,
                       size_t                 length,
                       int                    argc,
                       const char * const     argv[],
                       struct cly_match *     matches)
{
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(word);
	cly_assert(length < CLY_ARG_MAX);
	cly_assert(strnlen(word, CLY_ARG_MAX) == length);
	cly_assert(argc >= 0);
	cly_assert(!argc || argv);
	cly_match_assert(matches);

	if (cly_edit_ison(context))
		cly_cmd_complete_args(command,
		                      directory,
		                      context,
		                      word,
		                      length,
		                      argc,
		                      argv,
		                      matches);
	else
		cly_shell_compl_talk("no ongoing edition");
}

/******************************************************************************
 * `edit' command handling.
 * Enter editon mode.
 ******************************************************************************/

struct cly_edit_work {
	struct cly_work        super;
	const struct cly_cmd * cmd;
};

static int
cly_edit_exec_work(struct cly_work * work, struct cly_context * context)
{
	const struct cly_edit_work * wk = (struct cly_edit_work *)work;

	return cly_begin_edit(context, wk->cmd);
}

static const struct cly_work_ops cly_edit_work_ops = {
	.exec    = cly_edit_exec_work,
	.release = cly_null_release_work
};

static int
cly_edit_parse_cmd(const struct cly_cmd * command,
                   const struct cly_dir * directory __unused,
                   struct cly_context *   context,
                   int                    argc __unused,
                   const char * const     argv[] __unused)
{
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argv);

	struct cly_edit_work * wk;
	int                    ret;

	/* Cannot fail. */
	wk = (struct cly_edit_work *)
	     cly_create_work(sizeof(*wk), &cly_edit_work_ops);
	wk->cmd = command;

	ret = cly_sched_work(context, (struct cly_work *)wk);
	if (ret) {
		cly_cmd_talk(command, "cannot schedule work.");
		goto destroy;
	}

	return 0;

destroy:
	cly_destroy_work((struct cly_work *)wk);

	return ret;
}

static const struct cly_cmd_ops cly_edit_cmd_ops = {
	.parse    = cly_edit_parse_cmd,
	.complete = cly_cmd_complete_args,
	.fini     = cly_cmd_null_fini
};

void
cly_edit_build_cmd(struct cly_dir * directory)
{
	cly_dir_assert(directory);

	struct cly_cmd * cmd;

	/*
	 * No need to check for returned code since cly_cmd_create() cannot fail
	 * with the "edit" name argument.
	 */
	cly_assert(sizeof("edit") <= CLY_ARG_MAX);
	cly_dir_create_cmdn_add(directory, &cmd, "edit", &cly_edit_cmd_ops);
}
