" Vim syntax for the `.orchard` config format (filetype `orchard`).
" Covers comments, directives, strings, numbers, booleans, keys,
" operators (= ; : , ?) and delimiters ({ } [ ]).

if exists("b:current_syntax")
  finish
endif

" `#` starts a comment running to end of line.
syn match orchardComment "#.*$"

" Directives (`@schema`, `@no-schema`, custom `@tags`) appear
" at the top of the file; allow leading whitespace.
syn match orchardDirective "^\s*@[A-Za-z_][A-Za-z0-9_-]*"

" Double-quoted strings with `\n \t \r \0 \\ \" \'` escapes.
syn region orchardString start=+"+ skip=+\\\\\|\\"+ end=+"+

" Single-quoted strings with the same escapes.
syn region orchardString start=+'+ skip=+\\\\\|\\'+ end=+'+

" Booleans must win over the generic key match below, so define them first.
syn keyword orchardBoolean true false

" Floats (with optional fraction and/or exponent) before plain integers so
" `1.0` and `1e3` highlight as one number.
syn match orchardNumber "-\=\<[0-9]\+\.[0-9]*\([eE][+-]\=[0-9]\+\)\=\>"
syn match orchardNumber "-\=\<[0-9]\+\.[0-9]*[eE][+-]\=[0-9]\+\>"
syn match orchardNumber "-\=\<[0-9]\+[eE][+-]\=[0-9]\+\>"
syn match orchardNumber "-\=\<[0-9]\+\>"

" A key is an identifier followed by `=` (assignment) or `{` (table
" shorthand), as in `name = "cherry";` or `target { ... }`.
syn match orchardKey "\<[A-Za-z_][A-Za-z0-9_]*\>\s*\(=\|{\)\@="

" Operators: assignment, statement terminator, schema `name: type`
" separator, list separator, and the optional `?` marker.
syn match orchardOperator "[=;:,?]"

" Table / list delimiters.
syn match orchardDelimiter "[{}\[\]]"

hi default link orchardComment Comment
hi default link orchardDirective Keyword
hi default link orchardString String
hi default link orchardNumber Number
hi default link orchardBoolean Boolean
hi default link orchardKey Identifier
hi default link orchardOperator Operator
hi default link orchardDelimiter Delimiter

let b:current_syntax = "orchard"
