#ifndef _CLY_DEL_H
#define _CLY_DEL_H

struct cly_dir;
struct lysc_node;

extern int
cly_del_make_cmd(struct cly_dir *         directory,
                 const struct lysc_node * node,
                 const char *             name);

#endif /* _CLY_DEL_H */
