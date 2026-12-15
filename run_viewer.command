#!/bin/sh
cd "$(dirname "$0")" || exit 1
if [ ! -x .venv-viewer/bin/python ]; then
  printf '%s\n' 'Install the viewer environment first; see README-viewer.md.'
  exit 1
fi
exec ./.venv-viewer/bin/python neuron_viewer.py "$@"
