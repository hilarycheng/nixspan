# Loaded on first use of the CLI. Keep the upstream parser, index, Git
# transport and theme loader. Only user packages can change outside pacman.
source $OMF_PATH/pkg/omf/functions/omf.fish
for name in omf.packages.install omf.packages.remove omf.cli.update omf.theme.set omf.index.update
    functions -q __nx_$name
    or functions --copy $name __nx_$name
end

function __nx_omf_user_package -a name
    if not string match -rq '^[a-zA-Z0-9][a-zA-Z0-9_.-]*$' -- "$name"
        echo 'omf: Invalid user package name.' >&2
        return 1
    end
    if test -d "$OMF_PATH/pkg/$name"; or test -d "$OMF_PATH/themes/$name"
        echo "omf: $name belongs to the oh-my-fish package. Use pacman to update it." >&2
        return 1
    end
end

function omf.packages.install -a spec
    set -l name (omf.packages.name "$spec")
    __nx_omf_user_package "$name"; or return 1
    command mkdir -p "$OMF_CONFIG/pkg"; or return 1
    # A function-local export restores OMF_PATH on return or interruption.
    set -lx OMF_PATH "$OMF_CONFIG"
    __nx_omf.packages.install $argv
end

function omf.packages.remove -a name
    __nx_omf_user_package "$name"; or return 1
    set -lx OMF_PATH "$OMF_CONFIG"
    __nx_omf.packages.remove $argv
end

function omf.cli.update
    if not set -q argv[1]
        for path in $OMF_CONFIG/{themes,pkg}/*
            test -d "$path"; and set -a argv (path basename -- "$path")
        end
    end
    if not set -q argv[1]
        omf.index.update
        return $status
    end
    for name in $argv
        __nx_omf_user_package "$name"; or return 1
    end
    __nx_omf.cli.update $argv
end

function omf.theme.set
    # Upstream checks the previous theme with cat, even on first use.
    if not test -e "$OMF_CONFIG/theme"
        echo default >? "$OMF_CONFIG/theme"; or return 1
    end
    __nx_omf.theme.set $argv
end

function omf.cli.destroy
    echo 'omf: Use pacman to remove the oh-my-fish package.' >&2
    return 1
end

function omf.version
    # The archive has no .git directory. Never report an enclosing repo.
    echo 043699af
end

function omf.cli.channel
    if set -q argv[1]
        echo 'omf: Use pacman to update the oh-my-fish package.' >&2
        return 1
    end
    echo pacman
end

# This command reads both the packaged and personal repository lists.
# Use Native gawk here without changing the user's awk or cwd sandbox.
function omf.index.update
    set -lx PATH /usr/libexec/omf $PATH
    __nx_omf.index.update $argv
end

# One absolute path per package can exceed the Windows command line
# limit. Send names through a pipe, even when the index spans many repos.
function omf.index.query
    set -lx NX_OMF_TYPE any
    set -lx NX_OMF_NAME ''
    set -lx NX_OMF_TEXT ''
    for arg in $argv
        switch "$arg"
            case --type=any --type=theme --type=plugin
                set NX_OMF_TYPE (string sub -s 8 -- "$arg")
            case '--name=*'
                set NX_OMF_NAME (string sub -s 8 -- "$arg")
            case '--text=*'
                set NX_OMF_TEXT (string sub -s 8 -- "$arg")
            case '*'
                echo "Invalid search term: '$arg'" >&2
                return 1
        end
    end
    set -l files (omf.index.path)/*/packages/*
    set -q files[1]; or return 1
    set -l result (printf '%s\0' $files | command gawk -f /usr/libexec/omf/query.awk)
    test $status -eq 0; and set -q result[1]; or return 1
    printf '%s\n' $result | command sort -d
end
