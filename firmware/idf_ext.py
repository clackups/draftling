"""Draftling extension for idf.py: the --lang-pack and --feature-pack options.

A language pack is the set of keyboard layouts, input methods and font
subsets built into the firmware (see the "Language pack" choice in
components/kb_layout/Kconfig.projbuild). Together with a board preset:

    idf.py --preset waveshare_rlcd42 --lang-pack jkv build

or, equivalently, with the environment variable:

    DRAFTLING_LANG_PACK=jkv idf.py --preset waveshare_rlcd42 build

A feature pack is an optional feature left out of the released images
(the "DRAFTLING Feature Packs" menu in
components/editor/Kconfig.projbuild). --feature-pack takes a
comma-separated list of them (environment variable
DRAFTLING_FEATURE_PACKS):

    idf.py --preset waveshare_rlcd42 --feature-pack neo build

For any language pack other than "default", or any feature pack, this
  * moves the build directory from build/<board> to
    build/<variant>/<board> (and its sdkconfig with it), so the images
    of different variants never share a build tree; <variant> is the
    language pack (if not "default") and the feature packs, sorted,
    joined with "+": "jkv", "neo", "jkv+neo";
  * appends sdkconfig.defaults.lang_<pack> and
    sdkconfig.defaults.feature_<name> to the preset's
    SDKCONFIG_DEFAULTS;
  * passes -DDRAFTLING_LANG_PACK=<pack> and
    -DDRAFTLING_FEATURE_PACKS=<names>, which CMakeLists.txt checks
    against the sdkconfig.

The default pack without feature packs keeps the plain build/<board>
directories. The board id written into the image (components/fw_update)
is the last part of the build directory, the preset name, either way.
"""

import json
import os
from typing import Any

LANG_PACKS = ('default', 'jkv', 'chinese', 'indic')
ENV_VAR = 'DRAFTLING_LANG_PACK'
# Keep in step with FEATURE_PACKS in CMakeLists.txt and KNOWN_FEATURES
# in linux/draftling.mk and web_client/client.mk.
FEATURE_PACKS = ('neo',)
FEATURE_ENV_VAR = 'DRAFTLING_FEATURE_PACKS'


def _preset_cache_variable(project_dir: str, preset: str, name: str) -> str | None:
    path = os.path.join(project_dir, 'CMakePresets.json')
    try:
        with open(path) as f:
            presets = json.load(f).get('configurePresets', [])
    except (OSError, ValueError):
        return None
    for p in presets:
        if p.get('name') == preset:
            return p.get('cacheVariables', {}).get(name)
    return None


def _feature_list(value: str | None) -> list[str]:
    names = set()
    for part in (value or '').replace(' ', ',').split(','):
        part = part.strip().lower()
        if part:
            names.add(part)
    return sorted(names)


def action_extensions(base_actions: dict, project_path: str) -> dict:
    def lang_pack_callback(ctx: Any, global_args: Any, tasks: list) -> None:
        from idf_py_actions.errors import FatalError

        pack = global_args.get('lang_pack') or 'default'
        if pack not in LANG_PACKS:
            raise FatalError(f'Unknown language pack "{pack}"; choose one of: {", ".join(LANG_PACKS)}')
        features = _feature_list(global_args.get('feature_pack'))
        unknown = [f for f in features if f not in FEATURE_PACKS]
        if unknown:
            raise FatalError(f'Unknown feature pack(s) "{",".join(unknown)}"; '
                             f'known: {", ".join(FEATURE_PACKS)}')

        defines = global_args.define_cache_entry
        defines.append(f'DRAFTLING_LANG_PACK={pack}')
        # An empty list is passed too, so a default build in a
        # directory made for feature packs is caught as well.
        defines.append('DRAFTLING_FEATURE_PACKS=' + ','.join(features))
        parts = ([pack] if pack != 'default' else []) + features
        if not parts:
            return
        variant = '+'.join(parts)

        project_dir = os.path.realpath(global_args.project_dir)
        build_root = os.path.join(project_dir, 'build')
        build_dir = os.path.realpath(global_args.build_dir)
        rel = os.path.relpath(build_dir, build_root)
        if rel == '.':
            global_args.build_dir = os.path.join(build_root, variant)
        elif not rel.startswith('..') and not rel.startswith(variant + os.sep) and rel != variant:
            global_args.build_dir = os.path.join(build_root, variant, rel)
        # A build directory outside build/ was chosen with -B on
        # purpose; it is used as given.

        defines.append('SDKCONFIG=' + os.path.join(global_args.build_dir, 'sdkconfig'))
        base = None
        if global_args.get('preset'):
            base = _preset_cache_variable(project_dir, global_args.preset, 'SDKCONFIG_DEFAULTS')
        if not base:
            base = 'sdkconfig.defaults;sdkconfig.defaults.bluetooth'
        extra = ([f'sdkconfig.defaults.lang_{pack}'] if pack != 'default' else []) + \
            [f'sdkconfig.defaults.feature_{f}' for f in features]
        defines.append('SDKCONFIG_DEFAULTS=' + ';'.join([base] + extra))

    return {
        'version': '1',
        'global_options': [
            {
                'names': ['--lang-pack'],
                'help': ('Draftling language pack: ' + ', '.join(LANG_PACKS) +
                         '. Non-default packs build in build/<pack>/<board>.'),
                'envvar': ENV_VAR,
                'default': 'default',
            },
            {
                'names': ['--feature-pack'],
                'help': ('Draftling feature packs, comma-separated: ' + ', '.join(FEATURE_PACKS) +
                         '. Builds in build/<variant>/<board>, e.g. build/neo/<board>, '
                         'build/jkv+neo/<board>.'),
                'envvar': FEATURE_ENV_VAR,
                'default': '',
            },
        ],
        'global_action_callbacks': [lang_pack_callback],
    }
