#ifndef _CLY_ADD_H
#define _CLY_ADD_H

struct cly_dir;
struct lysc_node;

extern int
cly_add_make_cmd(struct cly_dir *         directory,
                 const struct lysc_node * node,
                 const char *             name);

#endif /* _CLY_ADD_H */
