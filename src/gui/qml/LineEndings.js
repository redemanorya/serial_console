.pragma library

// Only code is passed to the serial engine or stored in command JSON.
var choices = [
    { code: "CRLF", label: "CRLF(\\r\\n)" },
    { code: "LF",   label: "LF(\\n)" },
    { code: "CR",   label: "CR(\\r)" },
    { code: "NONE", label: "∅(无行尾)" }
]

function label(code) {
    const entry = choices.find(item => item.code === code)
    return entry ? entry.label : code
}
