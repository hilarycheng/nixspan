# Source from the installed Fish with -N -P -i -C. Keep settings in this session.
status is-interactive; and set -q fish_private_mode; or return 1
set -gx PATH /bin
set -gx LANG C.UTF-8
test -n "$TERM"; or set -gx TERM xterm-256color
set -q NIXSPAN_GIT_PROMPT; or set -g NIXSPAN_GIT_PROMPT 0
set -l share (path dirname (status fish-path))/share/nixspan
if string match -q '*/bin/fish*' (string replace -a '\\' / (status fish-path))
    set share /usr/share/nixspan
end
set -g NIXSPAN_STYLE $share/interactive.fish
source $NIXSPAN_STYLE; and source $share/prompt.fish
