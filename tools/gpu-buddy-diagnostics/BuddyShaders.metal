#include <metal_stdlib>
using namespace metal;
struct BuddyVertex {float4 position [[position]];};
vertex BuddyVertex buddy_vertex(uint vertexID [[vertex_id]]) {
 const float2 positions[3]={float2(-0.5,0.5),float2(0.5,0.5),float2(0,-0.5)};
 return {float4(positions[vertexID],0,1)};
}
fragment float4 buddy_fragment() {return float4(1,0,1,1);}
