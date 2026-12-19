# Source this file in an interactive -N session. No universal settings.
status is-interactive; or return 0
if not set -q TERM[1]; or test "$TERM" = dumb; or test -n "$NO_COLOR"
    return 0
end

# Keep existing user choices. Use standard terminal colors on both light and
# dark backgrounds. The reader and completion pager remain Fish's own.
set -q fish_color_command; or set -g fish_color_command brgreen
set -q fish_color_keyword; or set -g fish_color_keyword brmagenta
set -q fish_color_param; or set -g fish_color_param cyan
set -q fish_color_quote; or set -g fish_color_quote yellow
set -q fish_color_comment; or set -g fish_color_comment brblack
set -q fish_color_error; or set -g fish_color_error brred
set -q fish_color_redirection; or set -g fish_color_redirection brcyan --bold
set -q fish_color_operator; or set -g fish_color_operator brcyan
set -q fish_color_escape; or set -g fish_color_escape brmagenta
set -q fish_color_end; or set -g fish_color_end green
set -q fish_color_valid_path; or set -g fish_color_valid_path --underline
set -q fish_color_autosuggestion; or set -g fish_color_autosuggestion brblack
set -q fish_color_selection; or set -g fish_color_selection --reverse
set -q fish_color_search_match; or set -g fish_color_search_match --reverse
set -q fish_pager_color_prefix; or set -g fish_pager_color_prefix --bold --underline
set -q fish_pager_color_description; or set -g fish_pager_color_description yellow
set -q fish_pager_color_progress; or set -g fish_pager_color_progress --reverse
set -q fish_pager_color_selected_background; or set -g fish_pager_color_selected_background --reverse
set -q CLICOLOR; or set -gx CLICOLOR 1
# An assignment preserves the previous status. Check the resulting variable
# so the first load can be chained with the prompt just like subsequent loads.
set -q CLICOLOR
