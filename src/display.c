#include "display.h"
#include "cly.h"
#include <sysexits.h>
#include <utils/pipe.h>
#include <utils/spawn.h>
#include <srutils/srepo/common.h>
#include <sys/prctl.h>

/******************************************************************************
 * Pager process logic.
 ******************************************************************************/

struct cly_pager {
	int   fd;
	pid_t pid;
};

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

/*
 * Execve(2) (child) pager process.
 *
 * As stated into sigprocmask(2), a child created via fork(2) inherits a
 * copy of its parent's signal mask; the signal mask is preserved across
 * execve(2).
 * In addition, as stated into sigaction(2), a child created via fork(2)
 * inherits a copy of its parent's signal dispositions. During an
 * execve(2), the dispositions of handled signals are reset to the
 * default; the dispositions of ignored signals are left unchanged.
 */
static __noreturn
void
cly_exec_child_pager(int                infd,
                     const sigset_t *   sigmask,
                     const char * const args[],
                     const char * const env[])
{
	cly_assert(infd >= 0);
	cly_assert(sigmask);

	int err __unused;

	if (ufd_dup2(infd, STDIN_FILENO))
		goto exit;

	if (ufd_close_range(STDERR_FILENO + 1, ~0U, 0))
		goto exit;

	/*
	 * Just in case we crash, set the parent-death signal to SIGTERM.
	 * Note that the parent-death signal setting is cleared at fork(2)'ing
	 * time and preserved across execve(2) most of the time.
	 * See prctl(2) for more informations.
	 */
	err = prctl(PR_SET_PDEATHSIG, SIGTERM);
	cly_assert(!err);

	/* Restore requested signals to default dispositions. */
	cly_restore_child_defsigs();

	/* Restore signal mask. */
	usig_procmask(SIG_SETMASK, sigmask, NULL);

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
	cly_assert(!pager->pid);
	cly_assert(terminal);
	cly_assert(terminal[0]);
	cly_assert(strnlen(terminal, CLY_TERM_SIZE_MAX) < CLY_TERM_SIZE_MAX);

	sigset_t old;
	int      ret;

	/*
	 * Make sure that cly_isending() returns a consistent result in cases
	 * where a signal happens in our back.
	 * We might otherwise miss a termination signal and spawn the pager
	 * child process which would keep waiting for user input...
	 */
	cly_block_child_sigs(&old);

	if (!cly_isending()) {
		int          fds[UPIPE_END_NR];
		int          pid;
		const char * args[] = {
			"less",
			"--no-init",
			"--ignore-case",
			"--no-lessopen",
			"--LONG-prompt",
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
			                     &old,
			                     args,
			                     (const char * const *)env);
			unreachable();
		}

		/* Parent... */

		upipe_close(fds[UPIPE_READ_END]);

		pager->fd = fds[UPIPE_WRITE_END];
		pager->pid = pid;

		cly_free(env[0]);

		cly_unblock_child_sigs(&old);

		return 0;

close:
		upipe_close(fds[UPIPE_READ_END]);
		upipe_close(fds[UPIPE_WRITE_END]);
free:
		cly_free(env[0]);
	}
	else
		ret = -EINTR;

	cly_unblock_child_sigs(&old);

	return ret;
}

static void
cly_pager_kill(const struct cly_pager * pager, int signum)
{
	cly_assert(pager);
	cly_assert(signum > 0);

	if (pager->pid > 0) {
		cly_pager_assert(pager);

		int err __unused;

		err = usig_kill(pager->pid, signum);
		cly_assert(err != -EPERM);
	}
}

static
void
cly_pager_wait_child(struct cly_pager * pager)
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

	pager->pid = 0;
}

static
void
cly_pager_stopn_wait(struct cly_pager * pager)
{
	cly_pager_assert(pager);

	upipe_close(pager->fd);
	cly_pager_wait_child(pager);
}

static struct cly_pager cly_the_pager;

/******************************************************************************
 * Display logic.
 ******************************************************************************/

void
cly_display_kill(int signum)
{
	cly_assert(signum > 0);

	cly_pager_kill(&cly_the_pager, signum);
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

		err = cly_pager_start(&cly_the_pager,
		                      terminal,
		                      mode == CLY_DISPLAY_AUTO_MODE);
		if (err) {
			cly_cmd_talk(command,
			             "cannot spawn display pager: %s",
			             strerror(-err));
			return err;
		}

		display->out = fdopen(cly_pager_input(&cly_the_pager), "w");
		if (display->out) {
			display->mode = mode;
			return 0;
		}

		cly_cmd_talk(command,
		             "cannot create display pager output stream: %s",
		             strerror(errno));
		cly_pager_stopn_wait(&cly_the_pager);

		return -EPERM;
	}
	else {
		display->mode = mode;
		display->out = stdout;
		return 0;
	}
}

void
cly_display_close_stdio(struct cly_display_stdio * display)
{
	cly_display_assert_stdio(display);

	if (cly_isinteract && (display->mode != CLY_DISPLAY_RAW_MODE)) {
		fclose(display->out);
		cly_pager_wait_child(&cly_the_pager);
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
		err = cly_pager_start(&cly_the_pager,
		                      terminal,
		                      mode == CLY_DISPLAY_AUTO_MODE);
		if (err) {
			cly_cmd_talk(command,
			             "cannot spawn display pager: %s",
			             strerror(-err));
			return -EPERM;
		}

		err = srepo_open_fd_print(&display->out,
		                          cly_pager_input(&cly_the_pager));
		if (err == SR_ERR_OK) {
			display->mode = mode;
			return 0;
		}

		cly_cmd_talk(command,
		             "cannot create display pager output stream: %s",
		             sr_strerror(err));
		cly_pager_stopn_wait(&cly_the_pager);

		return -EPERM;
	}
	else {
		display->mode = mode;

		err = srepo_open_stdio_print(&display->out, stdout);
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

	if (cly_isinteract && (display->mode != CLY_DISPLAY_RAW_MODE))
		cly_pager_stopn_wait(&cly_the_pager);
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
