#include "leaf.h"
#include "change.h"
#include "arg.h"
#include "match.h"
#include "cmd.h"
#include "cly.h"

int
cly_leaf_parse_parm(const struct cly_arg *    argument,
                    const struct cly_cmd *    command,
                    int                       argc __unused,
                    const char * const        argv[],
                    struct cly_change_batch * changes)
{
	cly_leaf_assert_parm((const struct cly_leaf_parm *)argument);
	cly_cmd_assert(command);
	cly_assert(argc == 1);
	cly_assert(argv);
	cly_assert(argv[0]);
	cly_assert(strnlen(argv[0], CLY_ARG_MAX) < CLY_ARG_MAX);
	cly_change_assert_batch(changes);

	const struct cly_leaf_parm * parm = (const struct cly_leaf_parm *)
	                                    argument;
	const char *                 str = argv[0];
	size_t                       len;
	int                          ret;

	if (cly_change_batch_full(changes)) {
		cly_cmd_talk(command, "too many arguments");
		return -E2BIG;
	}

	len = strcspn(str, "=");
	if ((len != parm->super.len) ||
	    (str[len] != '=') ||
	    memcmp(str, parm->super.name, parm->super.len))
		return 0;

#warning Implement leaf value help and display it in case of error
	str = &str[len + 1];
	len = strlen(str);
	if (!len) {
		if (srepo_sch_is_key((const struct lysc_node *)parm->leaf) ||
		    srepo_sch_is_mandatory((const struct lysc_node *)
		                           parm->leaf)) {
			cly_cmd_talk(command,
			             "missing %s parameter value",
			             parm->super.name);
			return -EINVAL;
		}

		ret = cly_change_push_batch(changes,
		                            CLY_DELETE_CHANGE_TYPE,
		                            (const struct lysc_node *)
		                            parm->leaf,
		                            NULL);
	}
	else if (!strcmp(str, "default")) {
		if (srepo_sch_is_key((const struct lysc_node *)parm->leaf) ||
		    !srepo_sch_leaf_dflt(parm->leaf)) {
			cly_cmd_talk(command,
			             "%s parameter has no default value",
			             parm->super.name);
			return -EINVAL;
		}

		ret = cly_change_push_batch(changes,
		                            CLY_DELETE_CHANGE_TYPE,
		                            (const struct lysc_node *)
		                            parm->leaf,
		                            NULL);
	}
	else {
		sr_error_t err;

		err = srepo_sch_validate_value((const struct lysc_node *)
		                               parm->leaf,
		                               str,
		                               len,
		                               NULL);
		if (err != SR_ERR_OK) {
			cly_cmd_talk(command,
			             "'%s': invalid %s parameter value",
			             str,
			             parm->super.name);
			return -EINVAL;
		}

		ret = cly_change_push_batch(changes,
		                            CLY_UPDATE_CHANGE_TYPE,
		                            (const struct lysc_node *)
		                            parm->leaf,
		                            str);
	}

	if (ret) {
		cly_assert(ret == -EEXIST);
		cly_cmd_talk(command,
		             "duplicate %s parameter",
		             parm->super.name);
		return -EEXIST;
	}

	return 1;
}

static void
cly_leaf_complete_term(const char *                 terminal,
                       size_t                       tlen,
                       const struct cly_leaf_parm * parameter,
                       const char *                 word,
                       size_t                       wlen,
                       struct cly_match *           matches)
{
	cly_assert(terminal);
	cly_assert(tlen);
	cly_assert(strlen(terminal) == tlen);
	cly_leaf_assert_parm(parameter);

	if (!wlen || ((wlen <= tlen) && !memcmp(word, terminal, wlen))) {
		char * kw;
		int    ret __unused;

		ret = cly_asprintf(&kw,
		                   "%s=%s",
		                   parameter->super.name,
		                   terminal);
		cly_assert((size_t)ret == (parameter->super.len + 1 + tlen));

		/*
		 * Give ownership of `kw' to `matches'. Allocated string
		 * ownership will be transfered from `matches' to readline(3) by
		 * cly_shell_complete().
		 * Readline(3) will free(3) it at completion process termination
		 * time.
		 */
		cly_match_push(matches, kw);
	}
}

static void
cly_leaf_complete_bool(const struct cly_leaf_parm * parameter,
                       const char *                 word,
                       size_t                       length,
                       struct cly_match *           matches)
{
	cly_leaf_complete_term("true",
	                       sizeof("true") - 1,
	                       parameter,
	                       word,
	                       length,
	                       matches);
	cly_leaf_complete_term("false",
	                       sizeof("false") - 1,
	                       parameter,
	                       word,
	                       length,
	                       matches);
}

static void
cly_leaf_complete_enum(const struct cly_leaf_parm *  parameter,
                       const struct lysc_type_enum * type,
                       const char *                  word,
                       size_t                        length,
                       struct cly_match *            matches)
{
	const struct lysc_type_bitenum_item * enm;

	LY_ARRAY_FOR_ITER(type->enums, typeof(*enm), enm) {
		size_t len;

		len = strnlen(enm->name, CLY_ARG_MAX);
		if (len && (len < CLY_ARG_MAX))
			cly_leaf_complete_term(enm->name,
			                       len,
			                       parameter,
			                       word,
			                       length,
			                       matches);
	}
}

static void
cly_leaf_complete_bits(const struct cly_leaf_parm *  parameter,
                       const struct lysc_type_bits * type,
                       const char *                  word,
                       size_t                        length,
                       struct cly_match *            matches)
{
	const struct lysc_type_bitenum_item * bts;

	LY_ARRAY_FOR_ITER(type->bits, typeof(*bts), bts) {
		size_t len;

		len = strnlen(bts->name, CLY_ARG_MAX);
		if (len && (len < CLY_ARG_MAX))
			cly_leaf_complete_term(bts->name,
			                       len,
			                       parameter,
			                       word,
			                       length,
			                       matches);
	}
}

static ssize_t
cly_leaf_make_ident_value(char                      value[CLY_ARG_MAX],
                          const struct lysc_ident * identity)
{
	const char * pref = identity->module->name;
	size_t       plen = strnlen(pref, CLY_ARG_MAX);
	const char * name = identity->name;
	size_t       nlen = strnlen(name, CLY_ARG_MAX);

	cly_assert(plen);
	cly_assert(plen <= CLY_ARG_MAX);
	cly_assert(nlen);
	cly_assert(nlen <= CLY_ARG_MAX);

	if ((plen + 1 + nlen) >= CLY_ARG_MAX)
		return -ENAMETOOLONG;

	memcpy(&value[0], pref, plen);
	value[plen] = ':';
	memcpy(&value[plen + 1], name, nlen);
	value[plen + 1 + nlen] = '\0';

	return (ssize_t)plen + 1 + (ssize_t)nlen;
}

#warning TODO: get rid of recursion
static void
cly_leaf_complete_derived_ident(const struct cly_leaf_parm * parameter,
                                const struct lysc_ident *    identity,
                                const char *                 word,
                                size_t                       length,
                                struct cly_match *           matches,
                                char                         string[CLY_ARG_MAX])
{
	LY_ARRAY_COUNT_TYPE idx;

	LY_ARRAY_FOR_INDEX(identity->derived, idx) {
		const struct lysc_ident * ident = identity->derived[idx];
		ssize_t                   len;

		len = cly_leaf_make_ident_value(string, ident);
		if (len > 0)
			cly_leaf_complete_term(string,
			                       len,
			                       parameter,
			                       word,
			                       length,
			                       matches);

		cly_leaf_complete_derived_ident(parameter,
		                                ident,
		                                word,
		                                length,
		                                matches,
		                                string);
	}
}

static void
cly_leaf_complete_identref(const struct cly_leaf_parm *         parameter,
                           const struct lysc_type_identityref * type,
                           const char *                         word,
                           size_t                               length,
                           struct cly_match *                   matches)
{
	LY_ARRAY_COUNT_TYPE bidx;
	char *              str;

	str = cly_malloc(CLY_ARG_MAX);
	cly_assert(str);

	/*
	 * As stated into setion 9.10.2 «The identityref's "base" Statement» of
	 * RFC7950...
	 */
#warning TODO: make sure that all generated completion matches / identities are \
         derived from all the identityref's base identities !!
	LY_ARRAY_FOR_INDEX(type->bases, bidx) {
		const struct lysc_ident * base = type->bases[bidx];
		LY_ARRAY_COUNT_TYPE       didx;

		LY_ARRAY_FOR_INDEX(base->derived, didx)
			cly_leaf_complete_derived_ident(parameter,
			                                base->derived[didx],
			                                word,
			                                length,
			                                matches,
			                                str);
	}

	cly_free(str);
}

static void
_cly_leaf_complete_parm(const struct cly_leaf_parm * parameter,
                        const char *                 word,
                        size_t                       length,
                        struct cly_match *           matches)
{
	cly_leaf_assert_parm(parameter);
	cly_match_assert(matches);

	if (cly_arg_complete_parm_name((const struct cly_arg_parm *)parameter,
	                                word,
	                                length,
	                                matches))
		return;

	if (!memcmp(word, parameter->super.name, parameter->super.len) &&
	    (word[parameter->super.len] == '=')) {
		/* Generate parameter value completion matches. */
		const struct lysc_type * type = parameter->leaf->type;

		word = &word[parameter->super.len + 1];
		length -= parameter->super.len + 1;

		switch (type->basetype) {
		case LY_TYPE_BOOL:
			cly_leaf_complete_bool(parameter,
			                       word,
			                       length,
			                       matches);
			break;

		case LY_TYPE_ENUM:
			cly_leaf_complete_enum(
				parameter,
				(const struct lysc_type_enum *)type,
				word,
				length,
				matches);
			break;

		case LY_TYPE_BITS:
			cly_leaf_complete_bits(
				parameter,
				(const struct lysc_type_bits *)type,
				word,
				length,
				matches);
			break;

		case LY_TYPE_IDENT:
			cly_leaf_complete_identref(
				parameter,
				(const struct lysc_type_identityref *)type,
				word,
				length,
				matches);
			break;

#warning Implement remaining value schema type completion support !!
		case LY_TYPE_UNION:
		case LY_TYPE_UNKNOWN:
		case LY_TYPE_BINARY:
		case LY_TYPE_UINT8:
		case LY_TYPE_UINT16:
		case LY_TYPE_UINT32:
		case LY_TYPE_UINT64:
		case LY_TYPE_STRING:
		case LY_TYPE_DEC64:
		case LY_TYPE_EMPTY:
		case LY_TYPE_INST:
		case LY_TYPE_LEAFREF:
		case LY_TYPE_INT8:
		case LY_TYPE_INT16:
		case LY_TYPE_INT32:
		case LY_TYPE_INT64:
			return;

		default:
			cly_assert(0);
		}

		if (cly_match_count(matches))
			cly_shell_enroll_display_compl(
				cly_arg_parm_display_list,
				(void *)parameter);
	}
}

void
cly_leaf_complete_parm(const struct cly_arg * argument,
                       const struct cly_cmd * command __unused,
                       const struct cly_dir * directory __unused,
                       struct cly_context *   context,
                       const char *           word,
                       size_t                 length,
                       int                    argc __unused,
                       const char * const     argv[] __unused,
                       struct cly_match *     matches)
{
	cly_leaf_assert_parm((const struct cly_leaf_parm *)argument);
	cly_cmd_assert(command);
	cly_dir_assert(directory);
	cly_assert_context(context);
	cly_match_assert(matches);

	if (cly_edit_ison(context)) {
		const struct cly_leaf_parm * parm =
			(const struct cly_leaf_parm *)argument;

		if (!cly_arg_parm_already_completed(
			(const struct cly_arg_parm *)parm,
			argc,
			argv))
			_cly_leaf_complete_parm(parm, word, length, matches);
	}
}

static int
cly_leaf_create_parm(struct cly_leaf_parm **       parameter,
                     const struct cly_arg_ops *    opers,
                     const struct lysc_node_leaf * leaf)
{
	cly_assert(parameter);
	cly_arg_assert_ops(opers);
	cly_assert(leaf);

	struct cly_leaf_parm * parm;
	int                    ret;

	parm = cly_malloc(sizeof(*parm));
	cly_assert(parm);

	ret = cly_arg_setup_parm(&parm->super,
	                         srepo_sch_node_name((const struct lysc_node *)
	                                             leaf),
	                         opers);
	if (!ret) {
		parm->leaf = leaf;
		*parameter = parm;

		return 0;
	}

	cly_free(parm);

	return ret;
}

int
cly_leaf_createn_add_parm(struct cly_leaf_parm **       parameter,
                          const struct cly_arg_ops *    opers,
                          const struct lysc_node_leaf * leaf,
                          struct cly_node *             cmd_or_arg)
{
	cly_assert(parameter);
	cly_arg_assert_ops(opers);
	cly_assert(leaf);
	cly_node_assert(cmd_or_arg);

	int ret;

	ret = cly_leaf_create_parm(parameter, opers, leaf);
	if (!ret) {
		cly_node_add_child(cmd_or_arg,
		                   *(struct cly_node **)parameter);
		return 0;
	}

	return ret;
}
