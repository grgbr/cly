#include "cly.h"
#include "build.h"
#include "list.h"
#include "cd.h"
#include "pwd.h"
#include "find.h"
#include "xpath.h"
#include "schema.h"
#include "edit.h"
#include "commit.h"
#include "discard.h"
#include "exit.h"
#include "quit.h"
#include <utils/signal.h>
#include <srutils/srepo/data.h>
#include <term.h>

/******************************************************************************
 * Utilities
 ******************************************************************************/

/*
 * Note that by default, readline(3) installs its own SIGWINCH signal handler.
 * No need to handle this ourself unless we configure readline(3) otherwise.
 * See section 2.5 "Readline Signal Handling" of readline user manual for more
 * informations.
 */
unsigned int
cly_term_cols(const struct cly_context * context)
{
	cly_assert_context(context);

	if (context->isatty) {
		int cols;

		rl_get_screen_size(NULL, &cols);
		cly_assert(cols > 0);

		return cols;
	}
	else
		return 0;
}

/*
 * Probe terminal for color support using low-level curses(3) API.
 * See terminfo(3NCURSES) man page for more infos.
 */
static bool
cly_term_has_colors(const struct cly_context * context)
{
	cly_assert_context(context);

	if (context->isatty) {
		int ret = -1;

		if (setupterm(NULL, STDOUT_FILENO, &ret) || (ret != 1)) {
			cly_warn("cannot setup terminal");
			cly_talk("cannot setup terminal: "
			         "color support disabled");
			return false;
		}

		ret = tigetnum("colors");
		cly_assert(ret >= -1);
		del_curterm(cur_term);

		if (ret <= 1) {
			cly_info("terminal has no color support");
			return false;
		}

		return true;
	}
	else
		return false;
}

/******************************************************************************
 * Work handling
 ******************************************************************************/

static void
cly_release_workq(struct cly_context * context)
{
	cly_assert_context(context);

	unsigned int w;

	for (w = 0; w < context->wkcnt; w++)
		cly_destroy_work(context->wkq[w]);

	context->wkcnt = 0;
}

static int
cly_exec_workq(struct cly_context * context)
{
	cly_assert_context(context);

	unsigned int w;
	int          ret;

	for (w = 0, ret = 0; (w < context->wkcnt) && !ret; w++) {
		struct cly_work * wk = context->wkq[w];

		ret = wk->ops->exec(wk, context);
	}

	cly_release_workq(context);

	return ret;
}

/******************************************************************************
 * Overall cly context handling
 ******************************************************************************/

void
cly_chdir(struct cly_context * context, const struct cly_dir * directory)
{
	cly_assert_context(context);
	cly_dir_assert(directory);

	if (context->interact) {
		char *  path;
		ssize_t len __unused;

		path = cly_malloc(CLY_PATH_MAX);
		cly_assert(path);
		len = cly_dir_mkabs(directory, path,  CLY_PATH_MAX);
		cly_assert(len > 0);

		cly_shell_set_prompt(path);

		cly_free(path);
	}

	context->cwd = directory;
}

static
int
cly_commit_cand_dstore(struct cly_context *   context,
                       const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_DIRTY_EDIT_STAT);
	cly_assert(context->cand_sess);
	cly_assert(!srepo_has_changes(context->cand_sess));
	cly_cmd_assert(command);

	sr_error_t err;

	err = srepo_validate(context->cand_sess, NULL);
	if (err != SR_ERR_OK) {
		cly_cmd_talk(command,
		             "cannot commit editions: invalid content: %s",
		             sr_strerror(err));
		return -EINVAL;
	}

	srepo_switch_dstore(context->cand_sess, SR_DS_RUNNING);
	err = srepo_copy_config(context->cand_sess, NULL, SR_DS_CANDIDATE);
	srepo_switch_dstore(context->cand_sess, SR_DS_CANDIDATE);
	if (err == SR_ERR_OK) {
		context->edit = CLY_CLEAN_EDIT_STAT;
		if (context->interact)
			cly_shell_update_prompt_suffix('$');
		return 0;
	}

	cly_cmd_talk(command, "cannot commit editions: %s", sr_strerror(err));

	return -EPERM;
}

static
int
cly_discard_cand_dstore(struct cly_context *   context,
                        const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_DIRTY_EDIT_STAT);
	cly_assert(context->cand_sess);
	cly_assert(!srepo_has_changes(context->cand_sess));
	cly_cmd_assert(command);

	sr_error_t err;

	err = srepo_copy_config(context->cand_sess, NULL, SR_DS_RUNNING);
	if (err == SR_ERR_OK) {
		context->edit = CLY_CLEAN_EDIT_STAT;
		if (context->interact)
			cly_shell_update_prompt_suffix('$');
		return 0;
	}

	cly_cmd_talk(command, "cannot discard editions: %s", sr_strerror(err));

	return -EPERM;
}

static
int
cly_open_cand_dstore(struct cly_context *   context,
                     const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_NONE_EDIT_STAT);
	cly_cmd_assert(command);

	sr_error_t err;
	int        ret = -EPERM;

#warning sr_lock() candidate store

	err = srepo_session_start(context->conn,
	                          SR_DS_CANDIDATE,
	                          &context->cand_sess);
	if (err != SR_ERR_OK)
		goto err;

	err = srepo_copy_config(context->cand_sess, NULL, SR_DS_RUNNING);
	if (err == SR_ERR_OK) {
		context->edit = CLY_CLEAN_EDIT_STAT;
		cly_info("entered edition");
		if (context->interact)
			cly_shell_update_prompt_suffix('$');
		return 0;
	}

	err = srepo_session_stop(context->cand_sess);
	if (err != SR_ERR_OK)
		ret = -ESHUTDOWN;

err:
	cly_cmd_talk(command, "cannot begin edition: %s", sr_strerror(err));

	return ret;
}

static
int
cly_close_cand_dstore(struct cly_context *   context,
                      const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_CLEAN_EDIT_STAT);
	cly_assert(context->cand_sess);
	cly_assert(!srepo_has_changes(context->cand_sess));
	cly_cmd_assert(command);

	sr_error_t err;

	err = srepo_session_stop(context->cand_sess);
	if (err != SR_ERR_OK)
		goto err;

	context->edit = CLY_NONE_EDIT_STAT;
	if (context->interact)
		cly_shell_update_prompt_suffix('>');

	cly_info("exited edition");

	return 0;

err:
	cly_cmd_talk(command, "cannot exit edition: %s", sr_strerror(err));

	return -ESHUTDOWN;
}

int
cly_begin_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		return cly_open_cand_dstore(context, command);

	case CLY_CLEAN_EDIT_STAT:
	case CLY_DIRTY_EDIT_STAT:
		cly_cmd_talk(command, "edition already ongoing");
		return 0;

	default:
		cly_assert(0);
	}
}

void
cly_alter_edit(struct cly_context * context)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_CLEAN_EDIT_STAT:
		cly_assert(context->cand_sess);
		context->edit = CLY_DIRTY_EDIT_STAT;
		if (context->interact)
			cly_shell_update_prompt_suffix('#');
		return;

	case CLY_DIRTY_EDIT_STAT:
		cly_assert(context->cand_sess);
		return;

	case CLY_NONE_EDIT_STAT:
	default:
		cly_assert(0);
	}
}

int
cly_commit_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		cly_cmd_talk(command, "no ongoing edition");
		return 0;

	case CLY_CLEAN_EDIT_STAT:
		cly_assert(context->cand_sess);
		cly_cmd_talk(command, "no edition to commit");
		return 0;

	case CLY_DIRTY_EDIT_STAT:
		return cly_commit_cand_dstore(context, command);

	default:
		cly_assert(0);
	}
}

int
cly_discard_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		cly_cmd_talk(command, "no ongoing edition");
		return 0;

	case CLY_CLEAN_EDIT_STAT:
		cly_assert(context->cand_sess);
		cly_cmd_talk(command, "no edition to discard");
		return 0;

	case CLY_DIRTY_EDIT_STAT:
		return cly_discard_cand_dstore(context, command);

	default:
		cly_assert(0);
	}
}

int
cly_end_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		cly_cmd_talk(command, "no ongoing edition");
		return 0;

	case CLY_CLEAN_EDIT_STAT:
		return cly_close_cand_dstore(context, command);

	case CLY_DIRTY_EDIT_STAT:
		cly_cmd_talk(command,
		             "cannot exit edition: uncommited changes left");
		return -EPERM;

	default:
		cly_assert(0);
	}
}

static int
cly_parse(struct cly_context * context, int argc, const char * const argv[])
{
	cly_assert_context(context);
	cly_assert_args(argc, argv);

	int ret;

	ret = cly_dir_parse_cmd(context->cwd, context, argc, argv);
	if (!ret && (context->cwd != &context->root))
		ret = cly_dir_parse_cmd(&context->root, context, argc, argv);

	if (ret == argc)
		return 0;

	if (!ret) {
		cly_talk("'%s': no such command", argv[0]);
		return -EINVAL;
	}

	cly_assert(ret < 0);

	return ret;
}

static int
cly_parse_expr_blk(struct cly_context *        context,
                   const struct cly_expr_blk * expr_block)
{
	cly_assert_context(context);
	cly_assert(expr_block);

	const struct cly_expr * expr;

	cly_expr_blk_foreach(expr_block, expr) {
		int ret;

		ret = cly_parse(context,
		                cly_expr_arg_cnt(expr),
		                cly_expr_args(expr));
		if (ret)
			return ret;
	}

	return 0;
}

static void
cly_complete(struct cly_match * matches,
             const char *       word,
             size_t             length,
             int                argc,
             const char * const argv[],
             void *             data)
{
	cly_assert(matches);
	cly_assert(word);
	cly_assert(length < CLY_ARG_MAX);
	cly_assert(strnlen(word, CLY_ARG_MAX) == length);
	cly_assert(argc >= 0);
	cly_assert(!argc || argv);

	struct cly_context * ctx = data;

	cly_dir_complete_cmd(ctx->cwd,
	                     ctx,
	                     word,
	                     length,
	                     argc,
	                     argv,
	                     matches);
	if (ctx->cwd != &ctx->root)
		cly_dir_complete_cmd(&ctx->root,
		                     ctx,
		                     word,
		                     length,
		                     argc,
		                     argv,
		                     matches);
}

static int
cly_init_context(struct cly_context * context, const char * const * style)
{
	cly_assert(context);
	cly_assert(style);

	int err;

	cly_init_log(CONFIG_CLY_LOG_SEVERITY_VALUE);

#if defined(CONFIG_CLY_DEBUG)
	/*
	 * SR_CTX_SET_PRIV_PARSED is required to print YANG diagram trees.
	 * In addition, SR_CTX_SET_PRIV_PARSED is activated for non-printed
	 * contexts only.
	 * This is why the SR_CTX_NO_PRINTED option must also be
	 * passed at the expense of reduced performances.
	 */
	err = sr_context_options(SR_CTX_NO_PRINTED | SR_CTX_SET_PRIV_PARSED,
	                         1,
	                         NULL);
	if (err != SR_ERR_OK) {
		cly_talk("cannot setup repo context options: %s",
		         sr_strerror(err));
		return err;
	}
#endif /* defined(CONFIG_CLY_DEBUG) */

	err = srepo_connect(&context->conn);
	if (err != SR_ERR_OK) {
		cly_talk("cannot open repo connection: %s",
		         sr_strerror(err));
		return err;
	}

	err = srepo_session_start(context->conn,
	                          SR_DS_OPERATIONAL,
	                          &context->oper_sess);
	if (err != SR_ERR_OK) {
		cly_talk("cannot start repo session: %s",
		         sr_strerror(err));
		goto disconnect;
	}

	err = srepo_acquire_context(context->oper_sess, &context->lyctx);
	cly_assert(!err);

	context->edit = CLY_NONE_EDIT_STAT;
	context->cand_sess = NULL;

	err = ly_out_new_file(stdout, &context->lyout);
	if (err != LY_SUCCESS) {
		cly_talk("cannot open yang output printer: %s",
		         ly_strerr(err));
		err = SR_ERR_LY;
		goto release;
	}

	context->wkcnt = 0;
	cly_dir_init_root(&context->root);
	context->cwd = &context->root;
	context->isatty = !!isatty(STDOUT_FILENO);
	context->colored = cly_term_has_colors(context);
	context->style = context->colored ? style : NULL;
	context->interact = false;

	return SR_ERR_OK;

release:
	srepo_release_context(context->oper_sess);
	srepo_session_stop(context->oper_sess);
disconnect:
	srepo_disconnect(context->conn);

	return err;
}

static int
cly_visitn_destroy_dir(struct cly_dir *    directory,
                       enum cly_walk_event event,
                       void *              data __unused)
{
	if (event == CLY_POST_WALK_EVT)
		cly_dir_destroy(directory);

	return CLY_CONT_WALK_RET;
}

static void
cly_fini_context(struct cly_context * context)
{
	cly_assert_context(context);

	cly_release_workq(context);
	if (context->edit != CLY_NONE_EDIT_STAT) {
		cly_assert(context->cand_sess);

		if (context->edit == CLY_DIRTY_EDIT_STAT)
			cly_talk("uncommited changes left: discarding..");
		srepo_discard_changes(context->cand_sess);
		srepo_copy_config(context->cand_sess, NULL, SR_DS_RUNNING);
		srepo_session_stop(context->cand_sess);
	}
	cly_dir_walk_safe(&context->root, cly_visitn_destroy_dir, NULL);
	cly_dir_fini_root(&context->root);
	ly_out_free(context->lyout, NULL, 0);
	srepo_release_context(context->oper_sess);
	srepo_session_stop(context->oper_sess);
	srepo_disconnect(context->conn);

	cly_fini_log();
}

/******************************************************************************
 * Top-level logic
 ******************************************************************************/

static const char * const cly_the_style[] = {
	[CLY_LABEL_STYLE_KIND]   = CLY_UNDERLINE_COLOR,
	[CLY_VALUE_STYLE_KIND]   = NULL,
	[CLY_KEY_STYLE_KIND]     = CLY_BOLD_COLOR,
	[CLY_DEFAULT_STYLE_KIND] = CLY_GRAY_COLOR,
	[CLY_ERROR_STYLE_KIND]   = CLY_BOLD_RED_COLOR
};

static sig_atomic_t cly_terminated;

static void
cly_handle_intr(int signo __unused)
{
	cly_shell_redisplay();
}

static void
cly_handle_term(int signo __unused)
{
	cly_shell_shutdown();
	cly_terminated = 1;
}

static void
cly_setup_sigs(void)
{
	struct sigaction act = { 0, };

	usig_emptyset(&act.sa_mask);
	usig_addset(&act.sa_mask, SIGINT);
	usig_addset(&act.sa_mask, SIGHUP);
	usig_addset(&act.sa_mask, SIGQUIT);
	usig_addset(&act.sa_mask, SIGTERM);

	act.sa_handler = cly_handle_intr;
	usig_action(SIGINT, &act, NULL);

	act.sa_handler = cly_handle_term;
	usig_action(SIGHUP, &act, NULL);
	usig_action(SIGQUIT, &act, NULL);
	usig_action(SIGTERM, &act, NULL);
}

static int
cly_init(struct cly_context * context)
{
	cly_assert(context);

	int ret;

	ret = cly_init_context(context, cly_the_style);
	if (ret)
		return ret;

	cly_list_build_cmd(&context->root);
	cly_chdir_build_cmd(&context->root);
	cly_pwd_build_cmd(&context->root);
	cly_find_build_cmd(&context->root);
	cly_xpath_build_cmd(&context->root);
	cly_schema_build_cmd(&context->root);
	cly_edit_build_cmd(&context->root);
	cly_commit_build_cmd(&context->root);
	cly_disc_build_cmd(&context->root);
	cly_exit_build_cmd(&context->root);
	cly_quit_build_cmd(&context->root);

	ret = cly_build_from_schema(context);
	if (ret)
		goto fini;

	return 0;

fini:
	cly_fini_context(context);

	return ret;
}

static void
cly_fini(struct cly_context * context)
{
	cly_fini_context(context);
}

int
main(int argc, const char * const argv[])
{
	struct cly_context ctx;
	int                ret;

	if ((argc < 1) || (argc > 2)) {
		cly_talk("invalid number of arguments");
		ret = -EINVAL;
		goto out;
	}

	cly_setup_sigs();

	ret = cly_init(&ctx);
	if (ret)
		goto out;

	if (argc == 1) {
		if (!ctx.isatty)
			/* Cannot run in interactive mode... */
			goto fini;

		ret = cly_shell_init(true,
		                     " \t;\n",
		                     '>',
		                     ctx.colored,
		                     cly_complete,
		                     &ctx);
		if (ret || cly_terminated)
			goto fini_shell;

		ctx.interact = true;
		while (true) {
			struct cly_expr_blk eblk = CLY_EXPR_BLK_INIT(eblk);

			ret = cly_shell_read_expr(&eblk);
			cly_assert(ret <= 0);
			if (!ret) {
				/* General expression syntax ok. */
				ret = cly_parse_expr_blk(&ctx, &eblk);
				if (!ret)
					ret = cly_exec_workq(&ctx);
			}

			/* Release expression block resources. */
			cly_expr_blk_fini(&eblk);

			if (ret == -ESHUTDOWN) {
				if (ctx.edit != CLY_DIRTY_EDIT_STAT)
					break;

				cly_talk("cannot quit: "
				         "uncommited changes left");
			}
		}

fini_shell:
		cly_shell_fini();
	}
	else /* if (argc == 2) */ {
		struct cly_expr_blk eblk = CLY_EXPR_BLK_INIT(eblk);

		if (cly_terminated)
			goto fini;

		ret = cly_expr_blk_parse_line(&eblk, cly_strdup(argv[1]));
		cly_assert(ret <= 0);
		if (!ret) {
			/* General expression syntax ok. */
			ret = cly_parse_expr_blk(&ctx, &eblk);
			if (!ret)
				ret = cly_exec_workq(&ctx);
		}

		/* Release expression block resources. */
		cly_expr_blk_fini(&eblk);
	}

	if ((ret == -ESHUTDOWN) && (ctx.edit != CLY_DIRTY_EDIT_STAT))
		ret = 0;

fini:
	cly_fini(&ctx);
out:
	return (!ret) ? EXIT_SUCCESS : EXIT_FAILURE;
}
