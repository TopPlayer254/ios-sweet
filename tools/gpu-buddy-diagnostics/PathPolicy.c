/* SPDX-License-Identifier: MIT */
#include "PathPolicy.h"
int gpd_app_node_allowed(int applications_component,uint64_t uid,uint64_t gid,
 uint32_t mode,uint64_t inode,uint32_t kind,int same_root_filesystem){
 if(!same_root_filesystem||(kind!=GPD_NODE_DIRECTORY&&kind!=GPD_NODE_REGULAR)||(mode&0022))return 0;
 if(uid==0)return 1;
 return applications_component&&kind==GPD_NODE_DIRECTORY&&uid==501&&gid==501&&mode==0755&&inode==23;
}
