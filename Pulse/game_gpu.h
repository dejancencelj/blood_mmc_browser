#pragma once

/* Grand šverc already requests the high-performance WebGL 2 adapter. Its
 * desktop renderer reads devicePixelRatio at startup and caps it at 1.5.
 * Adjust this input before initialization, keeping the CSS viewport intact. */
static const char pulse_game_scale_script[] =
    "(() => {"
    " if (self !== top || location.protocol !== 'https:' ||"
    "     (location.origin !== 'https://grandsverc.com' && location.origin !== 'https://www.grandsverc.com')) return;"
    " const native = Object.getOwnPropertyDescriptor(window, 'devicePixelRatio');"
    " if (native && !native.configurable) return;"
    " const ratio = window.devicePixelRatio || 1;"
    " Object.defineProperty(window, 'devicePixelRatio', {"
    "   configurable: true, enumerable: true,"
    "   get() { return 0.8 * Math.min(1.5, native?.get?.call(window) || ratio); }"
    " });"
    "})()";
