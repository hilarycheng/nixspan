# Keep the packaged key bindings and colours. Render status in the server
# so refreshing the clock never requires a shell, pipe or spare job slot.
set-environment -g BYOBU_BACKEND tmux
# Windows console input can deliver an Escape prefix and its suffix separately.
set-option -s escape-time 50
source-file /usr/share/byobu/keybindings/tmux-screen-keys.conf
source-file /usr/share/byobu/keybindings/f-keys.tmux
set-option -g default-shell /bin/bash
set-option -g default-command ""
set-option -g history-limit 10000
set-option -g display-panes-time 150
set-window-option -g mode-keys vi
set-option -g mouse off
set-option -g status-style bg=$BYOBU_DARK,fg=$BYOBU_LIGHT
set-window-option -g window-status-current-style bg=$BYOBU_ACCENT,fg=$BYOBU_HIGHLIGHT,bold
set-option -g status-interval 5
set-option -g status-left-length 32
set-option -g status-right-length 64
set-option -g status-left ' Byobu#{?NX_BYOBU_SESSION, #S,} | '
set-option -g status-right ' Panes: #{window_panes}'
%if #{!=:#{NX_BYOBU_DATE},0}
set-option -ag status-right ' | '$BYOBU_DATE
%endif
%if #{!=:#{NX_BYOBU_TIME},0}
set-option -ag status-right ' '$BYOBU_TIME
%endif
set-option -ag status-right ' '
