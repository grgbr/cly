#include "commit.h"
#include "edit.h"
#include "cmd.h"
#include "cly.h"

/******************************************************************************
 * `commit' command handling.
 * Commit configuration editions and exit edition mode when successful.
 ******************************************************************************/

struct cly_commit_work {
	struct cly_work        super;
	const struct cly_cmd * cmd;
};

static int
cly_commit_exec_work(struct cly_work * work, struct cly_context * context)
{
	const struct cly_commit_work * wk = (struct cly_commit_work *)work;

	return cly_commit_edit(context, wk->cmd);
}

static const struct cly_work_ops cly_commit_work_ops = {
	.exec    = cly_commit_exec_work,
	.release = cly_null_release_work
};

static int
cly_commit_parse_cmd(const struct cly_cmd * command,
                     const struct cly_dir * directory __unused,
                     struct cly_context *   context,
                     int                    argc __unused,
                     const char * const     argv[] __unused)
{
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_assert(argv);

	struct cly_commit_work * wk;
	int                      ret;

	/* Cannot fail. */
	wk = (struct cly_commit_work *)
	     cly_create_work(sizeof(*wk), &cly_commit_work_ops);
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

static const struct cly_cmd_ops cly_commit_cmd_ops = {
	.parse    = cly_commit_parse_cmd,
	.complete = cly_edit_complete_args,
	.fini     = cly_cmd_null_fini
};

void
cly_commit_build_cmd(struct cly_dir * directory)
{
	cly_dir_assert(directory);

	struct cly_cmd * cmd;

	/*
	 * No need to check for returned code since cly_cmd_create() cannot fail
	 * with the "commit" name argument.
	 */
	cly_assert(sizeof("commit") <= CLY_ARG_MAX);
	cly_dir_create_cmdn_add(directory, &cmd, "commit", &cly_commit_cmd_ops);
}
