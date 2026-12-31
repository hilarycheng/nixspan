# Per-installation paths. Keep the user's themes and settings out of package ownership.
set -gx PATH /bin
set -gx LANG C.UTF-8
set -gx XDG_CONFIG_HOME $HOME/.config
set -gx XDG_DATA_HOME $HOME/.local/share
set -gx XDG_CACHE_HOME $HOME/.cache
set -g fish_function_path $XDG_CONFIG_HOME/fish/functions /usr/share/fish/functions
set -g fish_complete_path $XDG_CONFIG_HOME/fish/completions /etc/fish/completions /usr/share/fish/completions
source /etc/fish/interactive.fish
if test -f $XDG_CONFIG_HOME/fish/config.fish
    source $XDG_CONFIG_HOME/fish/config.fish
end
if status is-interactive; and test -f /usr/share/omf/init.fish
    set -gx OMF_PATH /usr/share/omf
    set -gx OMF_CONFIG $XDG_CONFIG_HOME/omf
    source $OMF_PATH/init.fish
    # OMF may form //usr/... for its nested autoload paths. Register
    # the installed directories explicitly. Keep the user's paths first.
    set -l omf_functions $OMF_PATH/pkg/omf/functions
    set -g fish_function_path $fish_function_path[1] /etc/fish/omf \
        $omf_functions/{compat,core,index,packages,themes,bundle,util,repo,cli,search} \
        $fish_function_path[2..-1]
    # Resolve cd and the default prompt helpers after user overrides.
    # Leave repository discovery and dirty checks until the prompt is drawn.
    functions -q cd git_is_repo git_branch_name git_is_touched
end
