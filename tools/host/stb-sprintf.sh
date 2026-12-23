fmt=build/upstream/stb_sprintf.h
[[ ! -L $fmt ]]
if [[ ! -f $fmt ]]; then
    curl -fsSL --proto '=https' --retry 2 --remove-on-error \
        https://raw.githubusercontent.com/nothings/stb/f0569113c93ad095470c54bf34a17b36646bbbb5/stb_sprintf.h -o "$fmt"
fi
echo "e0b8c56e1084602290b9a17ef59f429b5293deb8cb9d8b0f20a14abc39b56520  $fmt" | sha256sum -c -
