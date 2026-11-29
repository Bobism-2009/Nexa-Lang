#version 450
// Written by tools/pack_relief_spv.py from include/gfx3d_relief.inc: edit the
// relief there, then run the tool again.
layout(location = 0) in vec3 vCol;
layout(location = 1) in vec2 vUv;
layout(location = 2) in vec3 vRN;
layout(location = 3) in vec3 vRP;
layout(location = 4) in vec4 vLight;
layout(push_constant) uniform PC {
    mat4 vp;
    mat4 light;
    vec4 eyeDepth;
    vec4 lightAmb;
    vec4 lcolCut;
    vec4 texel;
} pc;
layout(set = 0, binding = 0) uniform sampler2D uTex;
layout(set = 0, binding = 1) uniform sampler2D uRelief;
layout(set = 0, binding = 2) uniform sampler2D uShadow;
layout(location = 0) out vec4 frag;
#define uReliefOn pc.texel.w
#define uDepth pc.eyeDepth.w
#define uEye pc.eyeDepth.xyz
#define uToLight pc.lightAmb.xyz
#define uAmb pc.lightAmb.w
#define uLcol pc.lcolCut.xyz
#define uRTexel pc.texel.xy
#define uUp vec3(0.0, 1.0, 0.0)
#define NEXA_GRAD textureGrad
vec2 nexaUv;
vec3 nexaRelit;
float nexaAo;
float nexaSun;
vec2 nexaDx;
vec2 nexaDy;
float nexaH(vec2 q) { return NEXA_GRAD(uRelief, q, nexaDx, nexaDy).r; }
vec3 nexaK(vec3 n, vec3 l, float s) { return vec3(uAmb * (0.62 + 0.38 * dot(n, uUp))) + (1.0 - uAmb) * max(dot(n, l), 0.0) * s * uLcol; }
void nexaRelief() {
  nexaUv = vUv;
  nexaRelit = vec3(1.0);
  nexaAo = 1.0;
  nexaSun = 0.0;
  if (uReliefOn < 0.5) return;
  vec3 N = normalize(vRN);
  vec3 dp1 = dFdx(vRP);
  vec3 dp2 = dFdy(vRP);
  vec2 du1 = dFdx(vUv);
  vec2 du2 = dFdy(vUv);
  nexaDx = du1;
  nexaDy = du2;
  vec3 L = normalize(uToLight);
  float nl = dot(N, L);
  nexaSun = smoothstep(0.0, 0.2, nl);
  float foot = max(length(du1 / uRTexel), length(du2 / uRTexel));
  if (foot > 256.0) return;
  float near = 1.0 - smoothstep(2.5, 5.0, foot);
  vec3 p2 = cross(dp2, N);
  vec3 p1 = cross(N, dp1);
  float D = dot(dp1, p2);
  if (abs(D) < 1e-12) D = 1e-12;
  vec3 gu = (p2 * du1.x + p1 * du2.x) / D;
  vec3 gv = (p2 * du1.y + p1 * du2.y) / D;
  vec3 V = normalize(vRP - uEye);
  float vn = max(-dot(V, N), 0.2);
  vec2 off = vec2(dot(gu, V), dot(gv, V)) * (uDepth * near / vn);
  float steps = floor(mix(4.0, 14.0, clamp((1.0 - vn) * 1.25, 0.0, 1.0)));
  float prevF = 0.0;
  float prevD = 1.0 - nexaH(vUv);
  float hitF = near > 0.0 ? 1.0 : 0.0;
  for (int i = 1; i <= 14; i++) {
    if (near <= 0.0) break;
    float f = float(i) / steps;
    float d = 1.0 - nexaH(vUv + off * f) - f;
    if (d <= 0.0) {
      hitF = prevF + prevD / max(prevD - d, 0.00001) / steps;
      break;
    }
    if (float(i) >= steps) break;
    prevF = f;
    prevD = d;
  }
  nexaUv = vUv + off * hitF;
  vec2 e = max(uRTexel, 0.5 * (abs(du1) + abs(du2)));
  float h0 = nexaH(nexaUv);
  float hx = nexaH(nexaUv + vec2(e.x, 0.0)) - nexaH(nexaUv - vec2(e.x, 0.0));
  float hy = nexaH(nexaUv + vec2(0.0, e.y)) - nexaH(nexaUv - vec2(0.0, e.y));
  vec3 Nb = normalize(N - uDepth * (gu * (hx / (2.0 * e.x)) + gv * (hy / (2.0 * e.y))));
  float lit = 1.0;
  if (nl > 0.0 && near > 0.0) {
    vec2 toL = vec2(dot(gu, L), dot(gv, L)) * (uDepth / max(nl, 0.25)) * (1.0 - h0);
    float block = 0.0;
    for (int i = 1; i <= 6; i++) {
      float t = float(i) / 6.0;
      block = max(block, nexaH(nexaUv + toL * t) - (h0 + (1.0 - h0) * t));
      if (block > 0.08) break;
    }
    lit = 1.0 - smoothstep(0.0, 0.08, block) * near;
  }
  nexaAo = mix(0.62, 1.0, smoothstep(0.05, 0.6, h0));
  nexaRelit = nexaK(Nb, L, lit) / max(nexaK(N, L, 1.0), vec3(0.02)) * nexaAo;
}
float nexaSeen(vec2 q, float ref) {
  if (q.x <= 0.0 || q.x >= 1.0 || q.y <= 0.0 || q.y >= 1.0) return 0.0;
  return (ref > texture(uShadow, q).r) ? 1.0 : 0.0;
}
float nexaPcf(vec2 uv, float ref) {
  vec2 st = uv * 1024.0 - 0.5;
  vec2 b = floor(st);
  vec2 f = st - b;
  vec2 c = (b + 0.5) / 1024.0;
  float t = 1.0 / 1024.0;
  float s00 = nexaSeen(c, ref);
  float s10 = nexaSeen(c + vec2(t, 0.0), ref);
  float s01 = nexaSeen(c + vec2(0.0, t), ref);
  float s11 = nexaSeen(c + vec2(t, t), ref);
  return mix(mix(s00, s10, f.x), mix(s01, s11, f.x), f.y);
}
void main() {
  nexaRelief();
  vec4 t = texture(uTex, nexaUv);
  if (pc.lcolCut.w > 0.5 && t.a < 0.5) discard;
  vec3 c = vCol * t.rgb;
  if (pc.texel.z > 0.5 && vLight.w > 0.0) {
    vec3 p = vLight.xyz / vLight.w;
    vec2 q = p.xy * 0.5 + 0.5;
    float nl = dot(normalize(vRN), normalize(uToLight));
    if (nl > 0.0 && p.z < 1.0 && q.x > 0.0 && q.x < 1.0 && q.y > 0.0 && q.y < 1.0) {
      float ref = p.z - 0.002;
      float w = 0.0;
      for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++)
          w += nexaPcf(q + vec2(float(i), float(j)) * (1.5 / 1024.0), ref);
      w /= 9.0;
      float face = clamp(nl * 5.0, 0.0, 1.0);
      nexaSun *= 1.0 - w * face;
      c *= mix(1.0, mix(1.0, 0.42, w), face);
    }
  }
  c *= mix(vec3(nexaAo), nexaRelit, nexaSun);
  frag = vec4(c, 1.0);
}
