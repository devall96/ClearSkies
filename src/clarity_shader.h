// Clear Skies: the shader around Cemu's Clarity code.
//
// Cemu's "Clarity" for Breath of the Wild (cemu_graphic_packs, BreathOfTheWild/Enhancements, shader
// 37040a485a29d54e: Clarity GFX by Jamie and Kiri with Crementif; presets by their named creators; CC0 1.0). On the
// Wii U it replaces the game's HDR -> LDR composite; here it replaces the same pass as each game's port translates
// it. The textures' descriptor set and bindings are the game's (its profile in clearskies_layer.c: Savage Wind's
// runtime/nvn/maxwell/translate.c puts t0, the HDR scene, at set 1 binding 32 and t1, the bloom, at binding 33); the
// screen coordinates come in v0 at location 0 and the colour goes out at location 0.
//
// The source given to shaderc is: #version, the preset's settings (cemu_presets.h, k_params), k_interface (with the
// game's set and bindings filled in), the game's finishing step (its profile's game_post(), or k_no_post), Cemu's
// functions (cemu_presets.h, k_cemu_functions), k_main.
#pragma once

#include "cemu_presets.h"

// scene_gain (the game's exposure times [clarity] brightness) is defined before it.
// After the settings, a printf format: set, the scene's binding, set, the bloom's binding. V0_INTERP is defined to the
// original shader's interpolation for v0 (it must match).
static const char k_interface[] =
    "layout(set = %d, binding = %d) uniform sampler2D t0;  // HDR scene (Cemu: textureUnitPS1)\n"
    "layout(set = %d, binding = %d) uniform sampler2D t1;  // bloom (Cemu: textureUnitPS0)\n"
    "layout(location = 0) V0_INTERP in vec4 v0;           // Cemu: passParameterSem0\n"
    "layout(location = 0) out vec4 c0;                    // Cemu: passPixelColor0\n"
    "vec4 hdr_tex(sampler2D tex, vec2 p) { return min(texture(tex, p), vec4(10000.0)) * scene_gain; }\n";

// A game whose own composite does more than BOTW's after the tone map keeps that step: game_post() runs on Clarity's
// colour just before it is written. Savage Wind's composite has none.
static const char k_no_post[] = "vec3 game_post(vec3 c) { return c; }\n";

// Writing the colour out. In place of the game's own composite: as it writes it (0..1, alpha 0).
static const char k_sdr_out[] = "vec4 clarity_out(vec3 c, vec2 p) { return vec4(c, 0.0); }\n";

// In place of a game's HDR tone-mapping, Clarity keeps its highlights above white as the game's HDR does: the game's
// "extended vanilla" curve (RenoDX's, which both games' HDR shaders use) is BOTW's 1 - e^-x up to a pivot and its
// tangent above, so up to the pivot the picture is Clarity's exactly, and above it Clarity's colour is scaled by how
// far that curve goes past the SDR one for this pixel's scene light.
// Per channel, Clarity's colour is scaled by how far the game's own HDR result goes past its own SDR one for this
// pixel, so Clarity's contrast is kept through the midtones. Where Clarity's colour has clipped at white, scaling would
// only brighten a flat white, so there the game's own HDR-minus-SDR difference is added instead, which brings back the
// detail and colour above white. (Adding it everywhere lifted the preset's darker midtones and flattened it.) The largest channel rolls off from half the
// display's peak to the peak, and the result is in the game's units (its white times game white), as its shader writes
// it. The game's settings come from hdr_params(): game white, peak (relative to game white), pivot.
static const char k_hdr_out[] =
    "float hdr_curve(float x, float pivot) {\n"
    "  return x <= pivot ? 1.0 - exp(-x) : 1.0 - exp(-pivot) + exp(-pivot) * (x - pivot);\n"
    "}\n"
    "vec4 clarity_out(vec3 c, vec2 p) {\n"
    "  vec4 hp = hdr_params();\n"
    "  if (hdr_sdr()) return vec4(c, hp.w);  // (the game's HDR shader, but an SDR picture)\n"
    "  float game = hp.x > 0.0 ? hp.x : 1.0, peak = hp.y > 1.0 ? hp.y : 1.0, pivot = hp.z > 0.0 ? hp.z : 0.18;\n"
    "  vec3 x = max(hdr_tex(t0, p).xyz + texture(t1, p).xyz * scene_gain, vec3(0.0));\n"
    "  float lum = max(dot(x, vec3(0.2989, 0.5866, 0.1144)), 0.0);\n"
    "  if (peak > 1.0) {  // the game's own HDR against its own SDR, per channel as the game blends them\n"
    "    float sdr = 1.0 - exp(-lum), w = sdr * sdr;\n"
    "    vec3 hue = lum > 1e-6 ? x / lum : vec3(1.0);\n"
    "    vec3 sv = clamp(mix(hue * sdr, 1.0 - exp(-x), w), 0.0, 1.0);\n"
    "    vec3 hv = max(mix(hue * hdr_curve(lum, pivot), vec3(hdr_curve(x.r, pivot), hdr_curve(x.g, pivot), hdr_curve(x.b, pivot)), w), sv);\n"
    "    vec3 lifted = c * hv / max(sv, vec3(1e-4));  // scaled as the game lifts this pixel: Clarity's look kept\n"
    "    vec3 above = c + (hv - sv);  // where Clarity clipped, the game's own detail and colour above white\n"
    "    c = mix(lifted, above, smoothstep(0.9, 1.0, max(c.r, max(c.g, c.b))));\n"
    "  }\n"
    "  float g = hdr_gamma();\n"
    "  if (g > 0.0) {  // the game's SDR match: encoded as sRGB, decoded with a power curve, as an SDR screen shows it\n"
    "    vec3 e = mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));\n"
    "    c = pow(max(e, vec3(0.0)), vec3(g));\n"
    "  }\n"
    "  float top = max(c.r, max(c.g, c.b)), knee = 0.5 * peak;\n"
    "  if (peak > 1.0 && top > knee) {\n"
    "    float r = peak - knee;\n"
    "    c *= (knee + r * (1.0 - exp(-(top - knee) / r))) / top;\n"
    "  }\n"
    "  return vec4(max(c, vec3(0.0)) * game, hp.w);\n"
    "}\n";

// Each game's HDR settings, read where its HDR shader reads them; hdr_params(): game white, peak, pivot, alpha;
// hdr_gamma(): the power curve its HDR shader matches SDR with (0: none). TOTK's port always matches gamma 2.2 in its
// tone map (it encodes as sRGB and decodes with 2.2, as most SDR screens and KDE's HDR mode show SDR). Savage Wind does
// its HDR gamma option when presenting (its tone map only uses it for the peak), so not here.
// Savage Wind: push constants (p[0]: game white, peak, pivot, hue); it writes alpha 1. (No % in these strings but %d.)
// hdr_sdr(): Savage Wind also draws SDR with this shader (0.7.1: its tone mapper off; 0.7.2: also Bloom at anything but
// 0 or 100%). The layer then sets p[4].z, which the game leaves at 0 (clearskies_layer.c, layer_CmdPushConstants).
static const char k_hdr_savage_wind[] =
    "layout(push_constant) uniform VkHdrParams { vec4 p[5]; } sw_hdr;\n"
    "vec4 hdr_params() { return vec4(sw_hdr.p[0].xyz, 1.0); }\n"
    "bool hdr_sdr() { return sw_hdr.p[4].z > 0.5; }\n"
    "float hdr_gamma() { return 0.0; }\n";
// TOTK's port: its support buffer's hdr (game white / HUD white, peak / game white, hue), at the byte its own HDR shader
// reads it (1440 in its first HDR version, 1472 now; pad[] is sized from that shader); pivot 0.18. (A format string:
// every game's is given the pad count.)
static const char k_hdr_totk[] =
    "layout(set = 1, binding = 0, std140) uniform SupportBuffer { vec4 pad[%d]; vec4 hdr; } support_buffer;\n"
    "vec4 hdr_params() { return vec4(support_buffer.hdr.xy, 0.18, 0.0); }\n"
    "bool hdr_sdr() { return false; }\n"
    "float hdr_gamma() { return 2.2; }\n";

// Cemu's main(), with Savage Wind's names. Clamped to [0, 1], then written by clarity_out() (k_sdr_out or k_hdr_out).
static const char k_main[] =
    "void main() {\n"
    "  vec3 bloom = texture(t1, v0.xy).xyz * scene_gain;\n"
    "#if (adjust_bloom == 1)\n"
    "  bloom *= bloomFactor;\n"
    "#endif\n"
    "#if (HDRpassing == 1)\n"
    "  vec3 color = HDRPass(t0, v0.xy).xyz;\n"
    "#else\n"
    "  vec3 color = hdr_tex(t0, v0.xy).xyz;\n"
    "#endif\n"
    "#if (lumapassing == 1)\n"
    "  color += vec3(lumasharping(t0, v0.xy));\n"
    "#endif\n"
    "  color += bloom;\n"
    "#if (Tone_map == -1)\n"
    "  color = clamp(color * Exposure, 0.0, 1.0);\n"
    "#elif (Tone_map == 0)\n"
    "  color = BotWToneMap(color);\n"
    "#elif (Tone_map == 1)\n"
    "  color = ReshadeToneMap(color);\n"
    "#elif (Tone_map == 2)\n"
    "  color = linearToneMapping(color);\n"
    "#elif (Tone_map == 3)\n"
    "  color = simpleReinhardToneMapping(color);\n"
    "#elif (Tone_map == 4)\n"
    "  color = lumaBasedReinhardToneMapping(color);\n"
    "#elif (Tone_map == 5)\n"
    "  color = whitePreservingLumaBasedReinhardToneMapping(color);\n"
    "#elif (Tone_map == 6)\n"
    "  color = RomBinDaHouseToneMapping(color);\n"
    "#elif (Tone_map == 7)\n"
    "  color = filmicToneMapping(color);\n"
    "#elif (Tone_map == 8)\n"
    "  color = Uncharted2ToneMapping(color);\n"
    "#elif (Tone_map == 9)\n"
    "  color = ACESFilm(color);  // (Cemu's pack tests a misspelt name here, so 9 does nothing there)\n"
    "#endif\n"
    "#if (blacknwhitepass == 1)\n"
    "  color = LevelsPass(color);\n"
    "#endif\n"
    "#if (cmatrix == 1)\n"
    "  color = ColorMatrixPass(color);\n"
    "#endif\n"
    "#if (Tech == 1)\n"
    "  color = TechnicolorPass(color);\n"
    "#endif\n"
    "#if (Techine == 1)\n"
    "  color = Technicolor2(color);\n"
    "#endif\n"
    "#if (post_process == 0)\n"
    "  color = BotWVibrance(color);\n"
    "#endif\n"
    "#if (post_process == 1)\n"
    "  color = Contrasty(color);\n"
    "#endif\n"
    "#if (dpxpass == 1)\n"
    "  color = DPXPass(color);\n"
    "#endif\n"
    "#if (Filmicpass == 1)\n"
    "  color = FilmPass(color);\n"
    "#endif\n"
    "#if (lggpass == 1)\n"
    "  color = LiftGammaGainPass(color);\n"
    "#endif\n"
    "#if (CurvesPss == 1)\n"
    "  color = CurvesPass(color);\n"
    "#endif\n"
    "#if (vibpass == 1)\n"
    "  color = VibrancePass(color);\n"
    "#endif\n"
    "  c0 = clarity_out(clamp(game_post(color), 0.0, 1.0), v0.xy);\n"
    "}\n";
