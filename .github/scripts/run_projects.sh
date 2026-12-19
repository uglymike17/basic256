#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# run_projects.sh <path-to-basic256-binary>
#
# Runs every project fixture in TestSuite/Projects headlessly via
# `basic256 -s <project folder>` and fails the CI step if any of them does
# not behave as its expect.txt says; then runs every File > New Project
# template in resources/templates (see the second loop below).
#
# A fixture is a folder holding expect.txt (TestSuite/Projects/shared, which
# has none, is a helper for outside_root, not a fixture). In expect.txt,
# lines starting with "# " are directives or comments:
#   # expect-exit: N      the exit code (default 0)
#   # expect-stderr: TEXT TEXT must appear in what the run prints on stderr
#   # run: PATH           what to pass instead of the folder, relative to it
#                         (e.g. project.json)
#   # cwd: temp           start the run from an empty temporary folder
#                         instead of TestSuite/Projects
# Every other line is the exact expected stdout (compared without CRs, so a
# Windows checkout's CRLF data files make no difference).
#
# A fixture expected to succeed must also end with PROJECT_TEST_PASSED and
# print no word "fail" -- the same rule run_testsuite.sh applies.
#
# Every run starts from a folder other than the project's own, so a passing
# run shows that paths are resolved against the project root and not the
# current folder.
# ─────────────────────────────────────────────────────────────────────────────
set -uo pipefail

BASIC256_BIN_ARG="${1:?Usage: run_projects.sh <path-to-basic256-binary>}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECTS_DIR="$(cd "${SCRIPT_DIR}/../../TestSuite/Projects" && pwd)"

# Resolve to an absolute path before any cd below -- the caller passes a
# path relative to the repo root (e.g. "build/basic256").
if command -v realpath >/dev/null 2>&1; then
    BASIC256_BIN="$(realpath "${BASIC256_BIN_ARG}")"
else
    BASIC256_BIN="$(cd "$(dirname "${BASIC256_BIN_ARG}")" && pwd)/$(basename "${BASIC256_BIN_ARG}")"
fi

# Headless Linux runners have no display server; see run_testsuite.sh.
if [ "$(uname -s)" = "Linux" ]; then
    export QT_QPA_PLATFORM=offscreen
fi
# The raw build tree has no Qt staged next to it yet; see run_testsuite.sh.
if [ -n "${QT_DIR:-}" ]; then
    export LD_LIBRARY_PATH="${QT_DIR}/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    export QT_PLUGIN_PATH="${QT_DIR}/plugins"
fi

TMP_CWD="$(mktemp -d)"
OUT_FILE="$(mktemp)"
ERR_FILE="$(mktemp)"
trap 'rm -rf "${TMP_CWD}" "${OUT_FILE}" "${ERR_FILE}"' EXIT

directive() {
    grep -m1 "^# $1: " "$2" | tr -d '\r' | sed "s/^# $1: //"
}

FAILED=0
COUNT=0
echo "==> Running the project fixtures in TestSuite/Projects via: ${BASIC256_BIN} -s"
for dir in "${PROJECTS_DIR}"/*/; do
    dir="${dir%/}"
    name="$(basename "${dir}")"
    expect="${dir}/expect.txt"
    [ -f "${expect}" ] || continue
    COUNT=$((COUNT + 1))

    want_exit="$(directive expect-exit "${expect}")"
    [ -n "${want_exit}" ] || want_exit=0
    want_err="$(directive expect-stderr "${expect}")"
    run="$(directive run "${expect}")"
    target="${dir}"
    [ -n "${run}" ] && target="${dir}/${run}"
    cwd="${PROJECTS_DIR}"
    [ "$(directive cwd "${expect}")" = "temp" ] && cwd="${TMP_CWD}"

    ( cd "${cwd}" && "${BASIC256_BIN}" -s "${target}" >"${OUT_FILE}" 2>"${ERR_FILE}" </dev/null )
    code=$?

    got_out="$(tr -d '\r' < "${OUT_FILE}")"
    got_err="$(tr -d '\r' < "${ERR_FILE}")"
    want_out="$(grep -v '^# ' "${expect}" | tr -d '\r')"

    problems=()
    [ "${code}" = "${want_exit}" ] || problems+=("exit code ${code}, expected ${want_exit}")
    if [ -n "${want_err}" ] && ! printf '%s' "${got_err}" | grep -qF -- "${want_err}"; then
        problems+=("stderr does not contain: ${want_err}")
    fi
    [ "${got_out}" = "${want_out}" ] || problems+=("stdout differs from expect.txt")
    if [ "${want_exit}" = "0" ]; then
        printf '%s\n%s' "${got_out}" "${got_err}" | grep -qw "fail" && problems+=("printed 'fail'")
        printf '%s' "${got_out}" | grep -q "PROJECT_TEST_PASSED" || problems+=("no PROJECT_TEST_PASSED marker")
    fi

    if [ "${#problems[@]}" -eq 0 ]; then
        echo "pass  ${name}"
    else
        echo "FAIL  ${name}"
        for p in "${problems[@]}"; do echo "      ${p}"; done
        echo "      --- stdout:"; printf '%s\n' "${got_out}" | sed 's/^/      /'
        echo "      --- stderr:"; printf '%s\n' "${got_err}" | sed 's/^/      /'
        FAILED=1
    fi
done

# ── The File > New Project templates ────────────────────────────────────────
# Each template in resources/templates must run straight after it is created.
# The templates are tested here as files rather than by making projects
# through the IDE: New Project is a dialog, and a hidden command-line flag
# only for CI would be more code to keep than this. So each template is
# copied to a temporary folder, {{NAME}} and {{DATE}} are filled in the way
# BasicProject::create() fills them, and a minimal project.json is added
# (create() writes a fuller one; only format, formatVersion and main matter
# for a run). What create() itself does is covered by running it in the IDE.
#
# A template passes when its run prints no ERROR and either ends with exit
# code 0 or is still running after TEMPLATE_LIMIT seconds -- the game waits
# for Esc, which never comes here. (Its ball starts at rest, so it never
# touches an edge and no sound is played on runners without audio.) macOS has
# no `timeout`, so the limit is a background watchdog, as in run_examples.sh.
TEMPLATES_DIR="$(cd "${SCRIPT_DIR}/../../resources/templates" && pwd)"
TEMPLATE_LIMIT=10
echo "==> Running the New Project templates in resources/templates"
for tdir in "${TEMPLATES_DIR}"/*/; do
    tdir="${tdir%/}"
    tname="$(basename "${tdir}")"
    COUNT=$((COUNT + 1))
    copy="${TMP_CWD}/template-${tname}"
    rm -rf "${copy}"
    cp -R "${tdir}" "${copy}"
    find "${copy}" -type f \( -name '*.kbs' -o -name '*.md' -o -name '*.json' \) | while IFS= read -r f; do
        sed -e 's/{{NAME}}/Template Test/g' -e "s/{{DATE}}/$(date +%Y-%m-%d)/g" "${f}" > "${f}.tmp" && mv "${f}.tmp" "${f}"
    done
    printf '{\n    "format": "basic256-project",\n    "formatVersion": 1,\n    "main": "main.kbs"\n}\n' > "${copy}/project.json"

    ( cd "${TMP_CWD}" && exec "${BASIC256_BIN}" -s "${copy}" ) >"${OUT_FILE}" 2>"${ERR_FILE}" </dev/null &
    pid=$!
    ( sleep "${TEMPLATE_LIMIT}" && kill -9 "${pid}" ) >/dev/null 2>&1 &
    watchdog=$!
    start=$(date +%s)
    wait "${pid}" 2>/dev/null
    code=$?
    kill "${watchdog}" >/dev/null 2>&1
    wait "${watchdog}" >/dev/null 2>&1
    seconds=$(( $(date +%s) - start ))

    got_out="$(tr -d '\r' < "${OUT_FILE}")"
    got_err="$(tr -d '\r' < "${ERR_FILE}")"
    problems=()
    if printf '%s\n%s' "${got_out}" "${got_err}" | grep -q "ERROR"; then
        problems+=("printed ERROR")
    elif [ "${seconds}" -lt "${TEMPLATE_LIMIT}" ] && [ "${code}" != "0" ]; then
        problems+=("exit code ${code}")
    fi
    if [ "${#problems[@]}" -eq 0 ]; then
        if [ "${seconds}" -ge "${TEMPLATE_LIMIT}" ]; then
            echo "pass  template ${tname}  (still running after ${TEMPLATE_LIMIT}s, no error)"
        else
            echo "pass  template ${tname}"
        fi
    else
        echo "FAIL  template ${tname}"
        for p in "${problems[@]}"; do echo "      ${p}"; done
        echo "      --- stdout:"; printf '%s\n' "${got_out}" | sed 's/^/      /'
        echo "      --- stderr:"; printf '%s\n' "${got_err}" | sed 's/^/      /'
        FAILED=1
    fi
done

if [ "${COUNT}" -eq 0 ]; then
    echo "==> FAIL: no fixtures found in ${PROJECTS_DIR}"
    exit 1
fi
if [ "${FAILED}" -ne 0 ]; then
    echo "==> FAIL: at least one project fixture failed"
    exit 1
fi
echo "==> ${COUNT} project fixtures and templates passed."
