#include "pager.h"
#include <sysexits.h>
#include <utils/pipe.h>
#include <utils/spawn.h>

static __noreturn __attribute__((noinline))
void
cly_exec_child_pager(int infd)
{
	cly_assert(infd >= 0);

	static const char * const args[] = {
		"less",
		"--no-init",
		"--ignore-case",
		"--quit-on-intr",
		"--no-lessopen",
		"--long-prompt",
		"--RAW-CONTROL-CHARS",
		"--chop-long-lines",
		"--shift=.25",
		"--tilde",
		"--use-color",
		"--",
		NULL
	};

	if (ufd_close_range(STDERR_FILENO + 1, ~0U, CLOSE_RANGE_UNSHARE))
		goto exit;

	if (ufd_dup2(infd, STDIN_FILENO))
		goto exit;

#if 0
	if (prctl(PR_SET_PDEATHSIG, SIGTERM))
		goto exit;
#endif

	/* execve(2) never returns in case of success... */
	etux_spawn_execvpe(args[0], (char * const *)args, environ);

exit:
	_exit(EX_OSERR);
}

int
cly_pager_open(struct cly_pager * pager)
{
	cly_assert(pager);

	int fds[UPIPE_END_NR];
	int ret;
	int pid;

	ret = upipe_open_anon(fds, O_CLOEXEC);
	if (ret)
		return ret;

	pid = etux_spawn_vfork();
	if (pid < 0) {
		ret = (int)pid;
		goto close;
	}

	if (!pid)
		/* Child... */
		cly_exec_child_pager(fds[UPIPE_READ_END]);

	upipe_close(fds[UPIPE_READ_END]);

	pager->fd = fds[UPIPE_WRITE_END];
	pager->pid = pid;

	return 0;

close:
	upipe_close(fds[UPIPE_READ_END]);
	upipe_close(fds[UPIPE_WRITE_END]);

	return ret;
}

void
cly_pager_close(const struct cly_pager * pager)
{
	cly_assert(pager);
	cly_assert(pager->fd >= 0);
	cly_assert(pager->pid > 0);

	siginfo_t stat;
	int       ret;

	upipe_close(pager->fd);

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
