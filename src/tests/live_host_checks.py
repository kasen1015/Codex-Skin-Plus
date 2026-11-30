"""显式授权后验证真实后台的独立恢复，始终按初始开关恢复，不修改会话和用户方案。"""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument('--host', type=Path, required=True)
parser.add_argument('--run', action='store_true')
args = parser.parse_args()
assert args.run, '真实页面回归必须显式提供 --run'


def command(name):
    response = subprocess.run([str(args.host.resolve()), '--command', json.dumps({'command': name})],
                              capture_output=True, encoding='utf8', check=True, timeout=8)
    result = json.loads(response.stdout)
    assert result['ok'], result
    return result['state']


def wait_state(pet, theme):
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        state = command('getState')
        if state['petApplied'] == pet and state['themeApplied'] == theme:
            return state
        time.sleep(.25)
    raise AssertionError(state)


initial = command('getState')
assert initial['petApplied'] and initial['themeApplied'], '需要两个模块均已实际生效的初始状态'
directory = Path(initial['dataDirectory'])
fingerprints = {name: hashlib.sha256((directory / name).read_bytes()).hexdigest()
                for name in ('样式配置.json', '外观方案.json', 'theme-library.json')}
try:
    command('restoreTheme')
    wait_state(True, False)
    command('applyTheme')
    wait_state(True, True)
    command('restorePet')
    wait_state(False, True)
    command('applyPet')
    final = wait_state(True, True)
    assert all(abs(value - 220) < 1 for value in final['petWidths']), final
    assert all(abs(value) < 1 for value in final['petRightEdgeErrors']), final
    for name, digest in fingerprints.items():
        assert hashlib.sha256((directory / name).read_bytes()).hexdigest() == digest, name + ' 被恢复操作修改'
    print(json.dumps({'passed': True, 'petWidths': final['petWidths'],
                      'rightEdgeErrors': final['petRightEdgeErrors'], 'settingsPreserved': True}, ensure_ascii=False))
finally:
    command('applyTheme')
    command('applyPet')
    wait_state(True, True)
