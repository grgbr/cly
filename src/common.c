#include "common.h"

bool cly_isinteract = false;

static void
cly_inhibit_log(void)
{
	/* Disable sysrepo / libyang logging entirely. */
	sr_log_set_cb(NULL);

	/* Disable libyang's logging of messages to standard error. */
	ly_log_options(LY_LOSTORE_LAST);

	srepo_log_setup(NULL);
}

#if defined(CONFIG_CLY_LOG)

struct elog_stdio cly_logger;

static void
cly_srlog_cb(sr_log_level_t level, const char * message)
{
	cly_assert(message);

	enum elog_severity svrt;

	switch (level) {
	case SR_LL_ERR:
		svrt = ELOG_ERR_SEVERITY;
		break;
	case SR_LL_WRN:
		svrt = ELOG_WARNING_SEVERITY;
		break;
	case SR_LL_INF:
		svrt = ELOG_NOTICE_SEVERITY;
		break;
	case SR_LL_VRB:
		svrt = ELOG_INFO_SEVERITY;
		break;
	case SR_LL_DBG:
		svrt = ELOG_DEBUG_SEVERITY;
		break;
	default:
		cly_assert(0);
		return;
	}

	elog_log((struct elog *)&cly_logger, svrt, "sysrepo: %s", message);
}

static void
cly_lylog_cb(LY_LOG_LEVEL level,
             const char * message,
             const char * data_path,
             const char * schema_path,
             uint64_t     line)
{
	cly_assert(message);

	enum elog_severity svrt;

	switch (level) {
	case LY_LLERR:
		svrt = ELOG_WARNING_SEVERITY;
		break;
	case LY_LLWRN:
		svrt = ELOG_NOTICE_SEVERITY;
		break;
	case LY_LLVRB:
		svrt = ELOG_INFO_SEVERITY;
		break;
	case LY_LLDBG:
		svrt = ELOG_DEBUG_SEVERITY;
		break;
	default:
		cly_assert(0);
		return;
	}

	if (data_path || schema_path || line) {
		char ln[21];

		if (line) {
			int ret __unused;

			ret = sprintf(ln, "%" PRIu64, line);
			cly_assert(ret > 0);
			cly_assert((size_t)ret < sizeof(ln));
		}
		else
			ln[0] = '\0';

		elog_log((struct elog *)&cly_logger,
		         svrt,
		         "libyang: [%s%s%s%s%s%s%s%s]: %s",
		         data_path ? "data:" : "",
		         data_path ? data_path : "",
		         (schema_path && data_path) ? "|" : "",
		         schema_path ? "schema:" : "",
		         schema_path ? schema_path : "",
		         (line & (data_path || schema_path)) ? "|" : "",
		         line ? "line:" : "",
		         line ? ln : "",
		         message);
	}
	else
		elog_log((struct elog *)&cly_logger,
		         svrt,
		         "libyang: %s",
		         message);
}

void
cly_init_log(const struct elog_stdio_conf * config)
{
	if (config->super.severity >= 0) {
		/* Setup our internal logger. */
		elog_init_stdio(&cly_logger, config);

		/* Disable all internal sysrepo / libyang logging messages... */
		sr_log_stderr(SR_LL_NONE);

		/*
		 * Install our sysrepo logging callback. It will always be
		 * called for every messages, regardless of any log level.
		 */
		sr_log_set_cb(cly_srlog_cb);

		/* Install our libyang logging callback. */
		ly_set_log_clb(cly_lylog_cb);

		srepo_log_setup((struct elog *)&cly_logger);
	}
	else
		cly_inhibit_log();
}

void
cly_fini_log(void)
{
	elog_fini_stdio(&cly_logger);
}

#else  /* !defined(CONFIG_CLY_LOG) */

void
cly_init_log(const struct elog_stdio_conf * config __unused)
{
	cly_inhibit_log();
}

#endif /* defined(CONFIG_CLY_LOG) */

#if defined(CONFIG_CLY_ASSERT)

#include "arg.h"
#include <stdbool.h>

void
cly_assert_args(int argc, const char * const argv[])
{
	cly_assert(argc > 0);
	cly_assert(argv);

	int    a;
	size_t len;

	for (a = 0, len = 0; a < argc; a++) {
		cly_assert(argv[a]);

		size_t alen = strnlen(argv[a], CLY_ARG_MAX);

		cly_assert(alen < CLY_ARG_MAX);

		len += alen;
		cly_assert(len < CLY_LINE_MAX);

		cly_assert(!_cly_arg_isstr_valid(argv[a], alen));
	}
}

#endif /* !defined(CONFIG_CLY_ASSERT) */

void *
cly_realloc(void * data, size_t size)
{
	cly_assert(size);

	data = realloc(data, size);
	if (!data)
		cly_abort();

	return data;
}

char *
cly_strdup(const char * string)
{
	cly_assert(string);

	char * str;

	str = strdup(string);
	if (!str)
		cly_abort();

	return str;
}

const char *
cly_render_string(const char * input, char output[CLY_RENDER_MAX])
{
	cly_assert(output);
	cly_assert(input);

	const char * in = input;
	char *       out = output;

	while ((*in != '\0') && (out < &output[CLY_RENDER_MAX - 1])) {
		if (isprint(*in))
			*out = *in;
		else
			*out = '?';

		in++;
		out++;
	}

	if (*in == '\0')
		*out = '\0';
	else
		memcpy(out - 3, "...", sizeof("..."));

	return output;
}

#if defined(CONFIG_CLY_ASSERT)

bool
cly_node_is_list_entry(const struct lysc_node * node)
{
	cly_assert(node);
	cly_assert((srepo_sch_node_type(node) == LYS_LIST) ||
	           (srepo_sch_node_type(node) == LYS_CONTAINER));

	do {
		if (srepo_sch_node_type(node) == LYS_LIST)
			return true;
		node = srepo_sch_node_parent(node);
	} while (node);

	return false;
}

#endif /* defined(CONFIG_CLY_ASSERT) */
