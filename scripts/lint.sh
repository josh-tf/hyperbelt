#!/usr/bin/env bash
# Every check .github/workflows/lint.yml runs, in seconds and without Unreal. The same file is in every mod's repo.
#   scripts/lint.sh          check
#   scripts/lint.sh --fix    fix what can be fixed for you, then check
# Needs uv, Node and shellcheck.
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1
ruff=(uvx --quiet ruff@0.17.8 check --quiet --output-format concise)
biome=(npx --yes @biomejs/biome@2.6.12 lint --reporter=concise --diagnostic-level=warn --error-on-warnings --no-errors-on-unmatched)
markdown=(npx --yes markdownlint-cli2@0.25.0)
failed=()
check() { # name, command...
    echo "== $1"
    "${@:2}" || failed+=("$1")
}
files() { git ls-files -z --cached --others --exclude-standard "$@"; }
shell() { files '*.sh' | xargs -0r shellcheck; }
documents() { files '*.md' | xargs -0r "${markdown[@]}" "$@" 2>&1 | { grep -E '^[^ ]+:[0-9]+' || true; }; return "${PIPESTATUS[1]}"; }
unused() { # Python names nothing uses. Blender and Unreal read the attributes we set, and http.server calls its methods by name.
    ! files 'scripts/*.py' 'tests/*.py' | xargs -0r uvx --quiet vulture@2.17 --ignore-names 'do_*,log_message,protocol_version' | grep -v 'unused attribute'
}

if [[ ${1:-} == --fix ]]; then
    "${ruff[@]}" --fix .
    "${biome[@]}" --write
    documents --fix
fi
check "Python (ruff)" "${ruff[@]}" .
check "Unused Python (vulture)" unused
check "JavaScript and HTML (Biome)" "${biome[@]}"
check "Shell (shellcheck)" shell
check "Documents (markdownlint)" documents
check "Workflows (actionlint)" uvx --quiet --from actionlint-py@1.7.12.25 actionlint
check "Workflow security (zizmor)" uvx --quiet zizmor@1.34.0 --offline --quiet .github
check "Links, plugin files and whitespace" python3 scripts/lint.py
if [[ -f scripts/localize.py ]]; then check "Translations" python3 scripts/localize.py --check; fi

if ((${#failed[@]})); then
    printf 'Failed: %s\n' "${failed[@]}" >&2
    exit 1
fi
echo "All checks passed"
