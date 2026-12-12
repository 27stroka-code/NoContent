"""Read-only, bounded ZIP/JAR audit. No third-party code is loaded/executed."""
import argparse, hashlib, io, json, re, tomllib, zipfile
from pathlib import Path, PurePosixPath

MAX_JAR = 128 * 1024 * 1024
MAX_TEXT = 4 * 1024 * 1024

def sha(data):
    return hashlib.sha256(data).hexdigest()

def read(z, name, limit=MAX_TEXT):
    info = z.getinfo(name)
    if info.file_size > limit:
        raise ValueError(f'entry exceeds limit: {name}')
    return z.read(info)

def inspect(data, path, depth=0):
    if depth > 4 or len(data) > MAX_JAR:
        raise ValueError('JAR size/depth limit')
    result = dict(path=path, bytes=len(data), sha256=sha(data), metadata={}, nested=[])
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        names = z.namelist()
        if len(names) > 100000 or sum(i.file_size for i in z.infolist()) > 512*1024*1024:
            raise ValueError('unpacked JAR limit')
        manifest = read(z, 'META-INF/MANIFEST.MF').decode('utf-8', 'replace') if 'META-INF/MANIFEST.MF' in names else ''
        result['manifest'] = manifest
        for name in ('META-INF/neoforge.mods.toml', 'META-INF/mods.toml', 'fabric.mod.json'):
            if name in names:
                text = read(z, name).decode('utf-8')
                result['metadata'][name] = json.loads(text) if name.endswith('.json') else tomllib.loads(text)
                result.setdefault('unresolved_placeholders', []).extend(sorted(set(re.findall(r'\$\{[^}]+\}', text))))
        result['evidence'] = {
            'network_classes': [n for n in names if n.endswith('.class') and re.search('packet|network|payload|codec', n, re.I)][:150],
            'screen_classes': [n for n in names if n.endswith('.class') and re.search('screen|menu|container', n, re.I)][:100],
            'mixins': [n for n in names if 'mixin' in n.lower() and n.endswith('.json')],
            'licenses': [n for n in names if re.search(r'(^|/)(licen[cs]e|copying|notice)', n, re.I)][:30],
            'models': sum('/models/' in n and not n.endswith('/') for n in names),
            'textures': sum('/textures/' in n and not n.endswith('/') for n in names),
            'sounds': sum('/sounds/' in n and not n.endswith('/') for n in names),
        }
        if 'META-INF/jarjar/metadata.json' in names:
            result['jarjar'] = json.loads(read(z, 'META-INF/jarjar/metadata.json'))
        for name in names:
            if name.endswith('.jar'):
                result['nested'].append(inspect(read(z, name, MAX_JAR), path+'!/'+name, depth+1))
    return result

def audit(archive, output):
    output.mkdir(parents=True, exist_ok=True)
    digest = hashlib.file_digest(archive.open('rb'), 'sha256').hexdigest()
    lock = dict(schema=1, minecraft='1.21.1', protocol=767, java=21,
                archive=dict(name=archive.name, bytes=archive.stat().st_size, sha256=digest),
                chosen_neoforge='21.1.238', server_neoforge=None,
                loader_resolution={'status':'not_run', 'selected_nested':None},
                profile_fixes=[], original_jars=[])
    with zipfile.ZipFile(archive) as z:
        for info in z.infolist():
            path = PurePosixPath(info.filename)
            if path.is_absolute() or '..' in path.parts or '\\' in info.filename or ':' in info.filename:
                raise ValueError('unsafe archive path')
            if info.filename.endswith('.jar'):
                lock['original_jars'].append(inspect(read(z, info.filename, MAX_JAR), info.filename))
    (output/'pack.lock.json').write_text(json.dumps(lock,ensure_ascii=False,indent=2),encoding='utf-8')
    rows=['# winterF: матрица совместимости', '',
          'Независимый статический аудит. Ни один JAR не изменён. Наличие метаданных не доказывает загрузку.',
          'Выбран путь Java runtime: оригинальные моды исполняет NeoForge, C++ не имитирует их регистрацию.',
          'Фактически выбранные вложения появятся только после успешного запуска загрузчика.', '',
          '| JAR / modId | Данные из файла | Стратегия / текущий результат |', '|---|---|---|']
    for jar in lock['original_jars']:
        ids=[]; deps=[]; licenses=[]
        for meta in jar['metadata'].values():
            for mod in meta.get('mods',[]): ids.append(str(mod.get('modId'))+' '+str(mod.get('version')))
            deps.extend(f'{owner}: {d}' for owner,ds in meta.get('dependencies',{}).items() for d in ds)
            licenses.append(str(meta.get('license','unknown')))
        e=jar['evidence']
        rows.append(f"| `{jar['path']}`<br>{', '.join(ids) or 'container / see lock'} | models={e['models']}, textures={e['textures']}, network hints={len(e['network_classes'])}, screens={len(e['screen_classes'])}; license={'; '.join(licenses)} | Runtime; сторона/каналы/семантика не подтверждены запуском; **не проверено** |")
        rows.extend(['',f"## {jar['path']}",f"SHA-256: `{jar['sha256']}`",'',
                     'Зависимости (side — сторона проверки зависимости, не сторона установки владельца):',
                     *['- `'+d.replace('|','&#124;')+'`' for d in deps],
                     '', 'Каналы/кодеки: пути классов в lock являются только указателями для исследования.',
                     'Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;',
                     'регистрация контента; модели/GUI; действия и серверный результат. Не запускались.',
                     'Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge',
                     'не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.', ''])
    # Keep the table contiguous; details follow the table.
    table=[x for x in rows if x.startswith('|')]
    details=[x for x in rows[8:] if not x.startswith('|')]
    (output/'compatibility-matrix.md').write_text('\n'.join(rows[:6]+table+['']+details),encoding='utf-8')
    print(json.dumps({'jars':len(lock['original_jars']),'sha256':digest,'bytes':archive.stat().st_size}))

if __name__ == '__main__':
    p=argparse.ArgumentParser();p.add_argument('archive',type=Path);p.add_argument('--output',type=Path,required=True)
    args=p.parse_args();audit(args.archive,args.output)
