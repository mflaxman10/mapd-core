#!/bin/bash

# Colours for messaging.
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[0;33m'
NC='\033[0m' # No Colour

# Defaults for parameterized options
OSS_DIR="./heavydb"                       # Open source repository.
INTERNAL_DIR="./heavydb-internal"         # Internal repository.
NUM_COMMITS_TO_ADVANCE="5"                # Number of commits advance.
LOG_LIMIT="500"                           # Limit to how far back in the log to look.

# Path to OSS scripts (relative to internal repo).
OSS_SCRIPTS_SOURCE="${INTERNAL_DIR}/scripts/ee_oss_scripts"
OSS_SCRIPTS="ee_oss_scripts"

# List of globals and what they are for
OSS_HEAD_TEXT=""                 # message portion of OSS head commit.
OSS_HEAD_INTERNAL_HASH=""        # internal branch's hash of equivalent OSS head commit.
TARGET_COMMIT_INTERNAL_HASH=""   # internal branch's commit to advance OSS to.
OSS_BEFORE_HEAD_TEXT=""          # message portion of commit before OSS head (OSS HEAD~1).
OSS_BEFORE_HEAD_INTERNAL_HASH="" # internal branch's hash of commit before OSS head.

# Errors out of script with an error message in red.
function error() {
  echo -e "ERROR: ${RED}$1${NC} Aborting..." >&2
  exit -1
}

# Log messages are written in green.
function log() {
  echo -e "${GREEN}$1${NC}"
}

# Warning messages are written in yellow.
function warning() {
  echo -e "${YELLOW}$1${NC}"
}

# quiet version of pushd to clean up logging.
function pushd() {
  command pushd "$@" > /dev/null
}

# quiet version of popd to clean up logging.
function popd() {
  command popd "$@" > /dev/null
}

function display_help() {
  echo "Advances the Open Source Repository with a number of commmits from the Internal "
  echo "Repository while stripping out content that should not be in the OS release."
  echo
  echo "Syntax: $1 [-h|n|o|i|l]"
  echo "options:"
  echo "h    Print help display"
  echo "n    Number of commits in to advance (${NUM_COMMITS_TO_ADVANCE})."
  echo "o    Path to contain Open source repo (${OSS_DIR})."
  echo "i    Path to contain Internal repo (${INTERNAL_DIR})."
  echo "l    How far back in the Internal log to look (${LOG_LIMIT})."
}

function process_options() {
  while getopts ":hn:o:i:l:" option; do
    case ${option} in
      h) # Display help
        display_help
        exit;;
      n) # Set custom number of commits
        NUM_COMMITS_TO_ADVANCE=${OPTARG}
        ;;
      o) # Set custom open source repo path
        OSS_DIR=${OPTARG}
        ;;
      i) # Set custom internal repo path
        INTERNAL_DIR=${OPTARG}
        ;;
      l) # Set custom log limit
        LOG_LIMIT=${OPTARG}
        ;;
      \?) # Unknown option
        error "Invalid option.";;
     esac
  done
}

function print_settings() {
  log "Number of commits set to (${NUM_COMMITS_TO_ADVANCE})."
  log "Open source repo dir set to (${OSS_DIR})."
  log "Internal repo source dir set to (${INTERNAL_DIR})."
  log "Log limit set to (${LOG_LIMIT})."
  log "OSS scripts path set to (${OSS_SCRIPTS})."
}

function confirm_directory_exists() {
  if [ -d $1 ]; then
    log "Found OSS directory: $1."
  else
    error "OSS directory $1 not found."
    exit -1
  fi
}

function checkout_master() {
  log "fetching latest master for $1."
  pushd $1
  git fetch --all
  git checkout origin/master
  popd
}

function copy_oss_scripts() {
  if [ -d $2 ]; then
    log "Found OSS scripts dir at target location ($2).  Re-using."
  elif [ -d $1 ]; then
    log "Copying OSS scripts from internal repo."
    cp -r $1 $2
  else
    error "Could not find OSS scripts dir in internal repo ($1)."
  fi
}

function find_oss_head_commit() {
  pushd ${OSS_DIR}
  OSS_HEAD_TEXT=""
  OSS_HEAD_TEXT=$(git log --pretty="format:%s" -n1)
  [[ -z ${OSS_HEAD_TEXT} ]] && error "could not determine OSS head commit."
  popd
  log "found OSS head commit text: (${OSS_HEAD_TEXT})"
}

function find_oss_head_in_internal() {
  pushd ${INTERNAL_DIR}
  OSS_HEAD_INTERNAL_HASH=""
  OSS_HEAD_INTERNAL_HASH=$(git log -n${LOG_LIMIT} --pretty="format:%h" \
    -F --grep "${OSS_HEAD_TEXT}")
  if [ -z ${OSS_HEAD_INTERNAL_HASH} ]; then
    error "could not find OSS head commit with text (${OSS_HEAD_TEXT}) in internal."
  fi
  popd
  log "found OSS head commit text: (${OSS_HEAD_TEXT}) in internal with hash \
(${OSS_HEAD_INTERNAL_HASH})."
}

function find_target_commit() {
  pushd ${INTERNAL_DIR}
  local num_commits_behind=$(git log --oneline ${OSS_HEAD_INTERNAL_HASH}..HEAD | wc -l)
  log "OSS is (${num_commits_behind}) commits behind internal."
  # We are displaying the commits ahead of OSS from INTERNAL_HEAD to OSS_HEAD,
  # so 'num_skips' will 'skip' any commits that are past the number we want to merge
  # in this run.  It is effectively a 'limit' rather than a 'skip'.
  local num_skips=$(( ${num_commits_behind} - ${NUM_COMMITS_TO_ADVANCE} ))
  TARGET_COMMIT_INTERNAL_HASH=""
  TARGET_COMMIT_INTERNAL_HASH=$(git log ${OSS_HEAD_INTERNAL_HASH}..HEAD \
    --skip ${num_skips} -n1 --pretty="format:%h")
  if [[ -z ${TARGET_COMMIT_INTERNAL_HASH} ]]; then
    error "could not find target commit (${num_skips} ahead of OSS head) in internal."
  fi
  popd
  log "new target commit hash in internal: (${TARGET_COMMIT_INTERNAL_HASH})."
}

function checkout_target_commit() {
  pushd ${INTERNAL_DIR}
  git checkout ${TARGET_COMMIT_INTERNAL_HASH}
  if [ $? -ne 0 ]; then
    error "failed to checkout target commit: (${TARGET_COMMIT_INTERNAL_HASH})"
  fi
  popd
  log "checked out new target (${TARGET_COMMIT_INTERNAL_HASH})."
}

function find_commit_before_oss_head() {
  pushd ${OSS_DIR}
  OSS_BEFORE_HEAD_TEXT=""
  OSS_BEFORE_HEAD_TEXT=$(git log --pretty="format:%s" -n1 HEAD~1)
  [[ -z ${OSS_BEFORE_HEAD_TEXT} ]] && error "could not find commit before oss head."
  popd
  log "found commit before OSS head: (${OSS_BEFORE_HEAD_TEXT})."
}

function find_commit_before_oss_head_in_internal() {
  pushd ${INTERNAL_DIR}
  OSS_BEFORE_HEAD_INTERNAL_HASH=""
  OSS_BEFORE_HEAD_INTERNAL_HASH=$(git log --pretty="format:%h" \
    -F --grep "${OSS_BEFORE_HEAD_TEXT}")
  if [[ -z ${OSS_BEFORE_HEAD_INTERNAL_HASH} ]]; then
    error "could not find commit before OSS head in internal."
  fi
  popd
  log "found commit before OSS head commit: (${OSS_BEFORE_HEAD_TEXT}) in internal \
with hash (${OSS_BEFORE_HEAD_INTERNAL_HASH})."
}

function rebase_internal_before_oss_head() {
  pushd ${INTERNAL_DIR}
  # This will cause an interactive prompt where we have to set all commits to edit.
  git rebase ${OSS_BEFORE_HEAD_INTERNAL_HASH} -x "../${OSS_SCRIPTS}/prepare_ee_repo -r; \
    git add -u; \
    ../${OSS_SCRIPTS}/prepare_ee_repo -r; \
    git commit --amend"
  while [ $? -ne 0 ]; do
    warning "Script paused because git rebase failed.  \
Likely there is a merge conflict that needs resolution.  \
Resolve the conflict and then resume the script with ENTER."
    read # wait for user input.
    git rebase --continue
  done
  popd
  log "finished rebase. $ret"
}

function create_patch() {
  pushd ${INTERNAL_DIR}
  # We only want to start patching from the first new commit, as the state of OSS
  # and Internal should be the same as of OSS_BEFORE_HEAD_INTERNAL_HASH.
  echo "git format-patch ${OSS_HEAD_INTERNAL_HASH} -o ../patches"
  git format-patch ${OSS_HEAD_INTERNAL_HASH} -o ../patches
  [ $? -ne 0 ] && error "could not create patch."
  popd
  log "created patches."
}

function apply_patch() {
  pushd ${OSS_DIR}
  ../${OSS_SCRIPTS}/os_ee_apply_patch
  [ $? -ne 0 ] && error "could not apply patch."
  popd
  log "applied patches."
}

# Execution start
process_options $@
print_settings
confirm_directory_exists ${OSS_DIR}
confirm_directory_exists ${INTERNAL_DIR}
checkout_master ${OSS_DIR}
checkout_master ${INTERNAL_DIR}
copy_oss_scripts ${OSS_SCRIPTS_SOURCE} ${OSS_SCRIPTS}

find_oss_head_commit
find_oss_head_in_internal
find_target_commit
checkout_target_commit
find_commit_before_oss_head
find_commit_before_oss_head_in_internal
rebase_internal_before_oss_head
find_oss_head_in_internal # rebase will have caused changes, so we need to find it again.
create_patch
apply_patch
