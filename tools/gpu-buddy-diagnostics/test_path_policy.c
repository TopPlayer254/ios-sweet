#include "PathPolicy.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 assert(gpd_app_node_allowed(0,0,0,0755,777,GPD_NODE_DIRECTORY,1));
 assert(gpd_app_node_allowed(0,0,0,0644,778,GPD_NODE_REGULAR,1));
 assert(gpd_app_node_allowed(1,501,501,0755,23,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(1,502,501,0755,23,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(1,501,502,0755,23,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(1,501,501,0775,23,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(1,501,501,0700,23,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(1,501,501,0755,24,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(1,501,501,0755,23,GPD_NODE_OTHER,1));
 assert(!gpd_app_node_allowed(1,501,501,0755,23,GPD_NODE_REGULAR,1));
 assert(!gpd_app_node_allowed(0,501,501,0755,23,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(1,501,501,0755,23,GPD_NODE_DIRECTORY,0));
 assert(!gpd_app_node_allowed(0,0,0,0755,777,GPD_NODE_DIRECTORY,0));
 assert(!gpd_app_node_allowed(0,0,0,0775,777,GPD_NODE_DIRECTORY,1));
 assert(!gpd_app_node_allowed(0,0,0,0755,777,GPD_NODE_OTHER,1));
 puts("GPU_APP_PATH_POLICY_HOST_PASS rootOwned stockParent wrongUIDGIDModeInode symlink otherPath filesystemRefusals");return 0;
}
