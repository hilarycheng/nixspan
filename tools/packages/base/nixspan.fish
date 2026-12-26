# Per-installation paths. Keep the user's themes and settings out of package ownership.
set -gx PATH /bin
set -gx LANG C.UTF-8
set -gx XDG_CONFIG_HOME $HOME/.config
set -gx XDG_DATA_HOME $HOME/.local/share
set -gx XDG_CACHE_HOME $HOME/.cache
set -g fish_function_path $XDG_CONFIG_HOME/fish/functions /usr/share/fish/functions
set -g fish_complete_path $XDG_CONFIG_HOME/fish/completions /usr/share/fish/completions
source /etc/fish/interactive.fish
if test -f $XDG_CONFIG_HOME/fish/config.fish
    source $XDG_CONFIG_HOME/fish/config.fish
end
if status is-interactive; and test -f /usr/share/omf/init.fish
    set -gx OMF_PATH /usr/share/omf
    set -gx OMF_CONFIG $XDG_CONFIG_HOME/omf
    source $OMF_PATH/init.fish
end
