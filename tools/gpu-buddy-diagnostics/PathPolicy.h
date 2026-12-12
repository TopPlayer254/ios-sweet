/* SPDX-License-Identifier: MIT */
#ifndef GPD_PATH_POLICY_H
#define GPD_PATH_POLICY_H
#include <stdint.h>
enum {GPD_NODE_DIRECTORY=1,GPD_NODE_REGULAR=2,GPD_NODE_OTHER=3};
/* Only SafeAppPath may authorize the exact existing Applications component.
 * mode contains permission/special bits, not the platform file type bits. */
int gpd_app_node_allowed(int applications_component,uint64_t uid,uint64_t gid,
 uint32_t mode,uint64_t inode,uint32_t kind,int same_root_filesystem);
#endif
