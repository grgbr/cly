#include "display.h"
#include "cly.h"
#include <sysexits.h>
#include <utils/pipe.h>
#include <utils/spawn.h>
#include <srutils/srepo/common.h>

#define cly_pager_assert(_pager) \
	cly_assert(_pager); \
	cly_assert((_pager)->fd >= 0); \
	cly_assert((_pager)->pid > 0)

/*
 * FIXME:
 * Is there a way to handle `less quit' command to prevent libyang from
 * outputting the following debug log message:
 *     -- libyang[0]: ly_write_: writing data failed (Broken pipe).
 * Maybe by installing a SIGPIPE handler instead of ignoring it ??
 * See:
 * - cly_setup_sigs(void),
 * - and libyang's ly_vprint_() / ly_write_() functions
 */

static
int
cly_pager_input(const struct cly_pager * pager)
{
	cly_pager_assert(pager);

	return pager->fd;
}

static __attribute__((noinline)) __noreturn
void
cly_exec_child_pager(int                infd,
                     const char * const args[],
                     const char * const env[])
{
	cly_assert(infd >= 0);

	if (ufd_dup2(infd, STDIN_FILENO))
		goto exit;

	if (ufd_close_range(STDERR_FILENO + 1, ~0U, 0))
		goto exit;

#if 0
	if (prctl(PR_SET_PDEATHSIG, SIGTERM))
		goto exit;
#endif

	/* execve(2) never returns in case of success... */
	etux_spawn_execvpe(args[0], (char * const *)args, (char * const *)env);

exit:
	_exit(EX_OSERR);
}

static
int
cly_pager_start(struct cly_pager * pager,
                const char *       terminal,
                bool               quit_if_one_screen)
{
	cly_assert(pager);
	cly_assert(terminal);
	cly_assert(terminal[0]);
	cly_assert(strnlen(terminal, CLY_TERM_SIZE_MAX) < CLY_TERM_SIZE_MAX);

	int          ret;
	int          fds[UPIPE_END_NR];
	int          pid;
	const char * args[] = {
		"less",
		"--no-init",
		"--ignore-case",
		"--no-lessopen",
		"--RAW-CONTROL-CHARS",
		"--chop-long-lines",
		"--shift=.25",
		quit_if_one_screen ? "--quit-if-one-screen" : NULL,
		NULL
	};
	char *       env[] = {
		NULL,
		"LESSSECURE=1",
		NULL
	};

	ret = cly_asprintf(&env[0], "TERM=%s", terminal);
	cly_assert(ret >= (int)sizeof("TERM="));

	ret = upipe_open_anon(fds, O_CLOEXEC);
	if (ret)
		goto free;

	pid = etux_spawn_fork();
	if (pid < 0) {
		ret = (int)pid;
		goto close;
	}

	if (!pid) {
		/* Child... */
		cly_exec_child_pager(fds[UPIPE_READ_END],
		                     args,
		                     (const char * const *)env);
		unreachable();
	}

	upipe_close(fds[UPIPE_READ_END]);

	pager->fd = fds[UPIPE_WRITE_END];
	pager->pid = pid;

	cly_free(env[0]);

	return 0;

close:
	upipe_close(fds[UPIPE_READ_END]);
	upipe_close(fds[UPIPE_WRITE_END]);
free:
	cly_free(env[0]);

	return ret;
}

static
void
cly_pager_wait_child(const struct cly_pager * pager)
{
	cly_pager_assert(pager);

	siginfo_t stat;
	int       ret;

	do {
		ret = etux_spawn_waitid(P_PID,
		                        pager->pid,
		                        &stat,
		                        WEXITED | __WNOTHREAD);
		etux_spawn_assert_api(!ret || (ret == -EINTR));
		etux_spawn_assert_intern(ret || (stat.si_pid == pager->pid));
		etux_spawn_assert_intern(ret || (stat.si_signo == SIGCHLD));
	} while (ret == -EINTR);

	switch (stat.si_code) {
	case CLD_EXITED:
		if (stat.si_status)
			cly_debug("pager exited with error status %d",
			          stat.si_status);
		break;

	case CLD_KILLED:
		cly_debug("pager killed with signal %s (%d)",
		          strsignal(stat.si_status),
		          stat.si_status);
		break;

	case CLD_DUMPED:
		cly_debug("pager coredumped with signal %s (%d)",
		          strsignal(stat.si_status),
		          stat.si_status);
		break;

	default:
		etux_spawn_assert_intern(0);
	}
}

static
void
cly_pager_stopn_wait(const struct cly_pager * pager)
{
	cly_pager_assert(pager);

	upipe_close(pager->fd);
	cly_pager_wait_child(pager);
}

int
cly_display_open_stdio(struct cly_display_stdio * display,
                       enum cly_display_mode      mode,
                       const char *               terminal,
                       const struct cly_cmd *     command)
{
	cly_assert(display);
	cly_display_assert_mode(mode);
	cly_assert(terminal);
	cly_assert(terminal[0]);
	cly_assert(strnlen(terminal, CLY_TERM_SIZE_MAX) < CLY_TERM_SIZE_MAX);
	cly_cmd_assert(command);

	if (cly_isinteract && (mode != CLY_DISPLAY_RAW_MODE)) {
		int err;

		err = cly_pager_start(&display->pager,
		                      terminal,
		                      mode == CLY_DISPLAY_AUTO_MODE);
		if (err) {
			cly_cmd_talk(command,
			             "cannot spawn display pager: %s",
			             strerror(-err));
			return err;
		}

		display->out = fdopen(cly_pager_input(&display->pager), "w");
		if (display->out) {
			display->mode = mode;
			return 0;
		}

		cly_cmd_talk(command,
		             "cannot create display pager output stream: %s",
		             strerror(errno));
		cly_pager_stopn_wait(&display->pager);

		return -EPERM;
	}
	else {
		display->mode = mode;
		display->out = rl_outstream;
		return 0;
	}
}

void
cly_display_close_stdio(struct cly_display_stdio * display)
{
	cly_display_assert_stdio(display);

	if (display->mode != CLY_DISPLAY_RAW_MODE) {
		fclose(display->out);
		cly_pager_wait_child(&display->pager);
	}
}

int
cly_display_open_srepo(struct cly_display_srepo * display,
                       enum cly_display_mode      mode,
                       const char *               terminal,
                       const struct cly_cmd *     command)
{
	cly_assert(display);
	cly_display_assert_mode(mode);
	cly_assert(terminal);
	cly_assert(terminal[0]);
	cly_assert(strnlen(terminal, CLY_TERM_SIZE_MAX) < CLY_TERM_SIZE_MAX);
	cly_cmd_assert(command);

	int err;

	if (cly_isinteract && (mode != CLY_DISPLAY_RAW_MODE)) {
		err = cly_pager_start(&display->pager,
		                      terminal,
		                      mode == CLY_DISPLAY_AUTO_MODE);
		if (err) {
			cly_cmd_talk(command,
			             "cannot spawn display pager: %s",
			             strerror(-err));
			return -EPERM;
		}

		err = srepo_open_fd_print(&display->out,
		                          cly_pager_input(&display->pager));
		if (err == SR_ERR_OK) {
			display->mode = mode;
			return 0;
		}

		cly_cmd_talk(command,
		             "cannot create display pager output stream: %s",
		             sr_strerror(err));
		cly_pager_stopn_wait(&display->pager);

		return -EPERM;
	}
	else {
		display->mode = mode;

		err = srepo_open_stdio_print(&display->out, rl_outstream);
		if (err == SR_ERR_OK)
			return SR_ERR_OK;

		cly_cmd_talk(command,
		             "cannot create display output stream: %s",
		             sr_strerror(err));

		return -EPERM;
	}
}

void
cly_display_close_srepo(struct cly_display_srepo * display)
{
	cly_display_assert_srepo(display);

	srepo_close_print(display->out);

	if (display->mode != CLY_DISPLAY_RAW_MODE)
		cly_pager_stopn_wait(&display->pager);
}

static void
cly_display_create_mode_parm(
	struct cly_arg_kword_parm **    parameter,
	const struct cly_arg_kword_term terminals[CLY_DISPLAY_MODE_NR])
{
	cly_assert(parameter);
	cly_arg_assert_terms(terminals, CLY_DISPLAY_MODE_NR);

	/*
	 * No need to check for returned code since this cannot fail with the
	 * "format" name argument.
	 */
	cly_assert(sizeof("pager") <= CLY_ARG_MAX);
	cly_arg_create_kword_parm(parameter,
	                          "pager",
	                          terminals,
	                          CLY_DISPLAY_MODE_NR);
}

void
cly_display_createn_add_mode_parm(
	struct cly_arg_kword_parm **    parameter,
	const struct cly_arg_kword_term terminals[CLY_DISPLAY_MODE_NR],
	struct cly_node *               cmd_or_arg)
{
	cly_assert(parameter);
	cly_arg_assert_terms(terminals, CLY_DISPLAY_MODE_NR);
	cly_node_assert(cmd_or_arg);

	cly_display_create_mode_parm(parameter, terminals);
	cly_node_add_child(cmd_or_arg, *(struct cly_node **)parameter);
}
