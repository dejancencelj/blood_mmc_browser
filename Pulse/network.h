#pragma once

/* Read the current document's timing buffer only while Network is open.
 * The first line is the summary, then one TSV row per HTTP(S) entry.
 * Keep query strings, fragments, credentials and response bodies out of the UI. */
static const char pulse_network_script[] =
    "(() => {"
    "const nav = performance.getEntriesByType('navigation')[0];"
    "const resources = performance.getEntriesByType('resource');"
    "const rows = []; let bytes = 0, known = 0;"
    "const size = n => n < 1024 ? n + ' B' : n < 1048576 ?"
    " (n / 1024).toFixed(1) + ' KB' : (n / 1048576).toFixed(1) + ' MB';"
    "const time = ms => ms >= 1000 ? (ms / 1000).toFixed(2) + ' s' : Math.round(ms) + ' ms';"
    "for (const e of [nav, ...resources.slice(-250)]) {"
    " if (!e || !/^https?:\\/\\//i.test(e.name)) continue;"
    " const url = new URL(e.name);"
    " const name = (url.host + url.pathname).slice(0, 512);"
    " const measured = e.encodedBodySize > 0 || e.transferSize > 0;"
    " if (measured) { bytes += e.encodedBodySize; known++; }"
    " const duration = e === nav && !e.loadEventEnd ? 'Loading' : time(e.duration);"
    " rows.push([name, e.responseStatus || '\u2014', measured ? size(e.encodedBodySize) : '\u2014', duration].join('\\t'));"
    "}"
    "let summary = rows.length + (rows.length === 1 ? ' request' : ' requests');"
    "if (resources.length > 250) summary += ' shown';"
    "if (known) summary += '  \u00b7  ' + size(bytes) + (known < rows.length ? ' known' : '');"
    "if (nav && nav.loadEventEnd) summary += '  \u00b7  Page load ' + time(nav.duration);"
    "return [summary, ...rows].join('\\n');"
    "})()";
