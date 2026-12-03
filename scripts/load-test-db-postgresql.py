#!/usr/bin/env python3
"""Copies the SQLite test database (make-test-db.py) into PostgreSQL.

    python scripts/load-test-db-postgresql.py aguara.db --psql C:/pgsql/bin/psql.exe \\
        --host localhost --port 5432 --user aguara --database aguara_prueba [--dump datos.sql]

The PostgreSQL database must already have the schema and nothing else: point
AguaraPOS at an empty database once (it creates the tables) and close it at the
first-administrator screen. The password goes in PGPASSWORD or pgpass.conf.

What the migrations write themselves (roles, VAT rates, units, payment methods,
expense categories) is already there, and is not copied. Everything goes in one
transaction, in the order the foreign keys need; then the id sequences move past
the last row and the statistics are updated.

--dump also writes the data as a plain SQL file (pg_dump, next to psql), to load
with psql on another server, PostgreSQL 10 included, prepared the same way.
"""
import argparse
import os
import sqlite3
import subprocess
import sys
import tempfile

# Filled by the migrations: identical on both sides
SEEDED = {'schema_migrations', 'roles', 'iva_cat', 'unidades_basicas', 'modos_de_pago', 'categorias_gasto'}


def ordered_tables(db):
    tables = [r[0] for r in db.execute("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%'")]
    needs = {t: {k[2] for k in db.execute('PRAGMA foreign_key_list("%s")' % t) if k[2] != t} for t in tables}
    order, done = [], set()
    while len(order) < len(tables):
        ready = sorted(t for t in tables if t not in done and needs[t] <= done)
        if not ready:
            sys.exit('circular foreign keys among: %s' % sorted(set(tables) - done))
        order += ready
        done.update(ready)
    return order


def literal(value):
    """CSV for COPY: NULL is an unquoted \\N, every text is quoted, so '' stays ''."""
    if value is None:
        return '\\N'
    if isinstance(value, (int, float)):
        return repr(value) if isinstance(value, float) else str(value)
    return '"' + str(value).replace('"', '""') + '"'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('sqlite')
    parser.add_argument('--psql', required=True, help='psql executable (any version from 10)')
    parser.add_argument('--host', default='localhost')
    parser.add_argument('--port', default='5432')
    parser.add_argument('--user', default='aguara')
    parser.add_argument('--database', required=True)
    parser.add_argument('--dump', help='also write the data as a plain SQL file')
    args = parser.parse_args()

    connection = ['-h', args.host, '-p', str(args.port), '-U', args.user, '-d', args.database]

    def psql(*extra, capture=True):
        result = subprocess.run([args.psql, '-X', '-q', '-v', 'ON_ERROR_STOP=1'] + connection + list(extra),
                                capture_output=capture, text=True, encoding='utf-8')
        if result.returncode != 0:
            sys.exit('psql failed:\n%s' % (result.stderr if capture else ''))
        return result.stdout if capture else ''

    found = psql('-At', '-c', "SELECT (SELECT MAX(version) FROM schema_migrations WHERE owner = 'core'),"
                              " (SELECT COUNT(*) FROM ventas) + (SELECT COUNT(*) FROM productos) + (SELECT COUNT(*) FROM usuarios)")
    version, rows = (int(x) for x in found.strip().split('|'))
    db = sqlite3.connect('file:%s?mode=ro' % args.sqlite.replace('\\', '/'), uri=True)
    local = db.execute("SELECT MAX(version) FROM schema_migrations WHERE owner = 'core'").fetchone()[0]
    if version != local:
        sys.exit('PostgreSQL is at migration %d and the file at %d: open both with the same AguaraPOS' % (version, local))
    if rows:
        sys.exit('the PostgreSQL database already has data: use an empty one')

    tables = [t for t in ordered_tables(db) if t not in SEEDED]
    with tempfile.TemporaryDirectory() as folder:
        script = ['\\set ON_ERROR_STOP 1', 'BEGIN;']
        for table in tables:
            columns = [c[1] for c in db.execute('PRAGMA table_info("%s")' % table)]
            count = db.execute('SELECT COUNT(*) FROM "%s"' % table).fetchone()[0]
            if not count:
                continue
            path = os.path.join(folder, table + '.csv')
            with open(path, 'w', encoding='utf-8', newline='\n') as out:
                key = 'id' if 'id' in columns else columns[0]
                for row in db.execute('SELECT %s FROM "%s" ORDER BY "%s"' % (', '.join('"%s"' % c for c in columns), table, key)):
                    out.write(','.join(literal(v) for v in row) + '\n')
            script.append("\\echo %s: %d" % (table, count))
            script.append("\\copy %s (%s) FROM '%s' WITH (FORMAT csv, NULL '\\N')"
                          % (table, ', '.join(columns), path.replace('\\', '/')))
        for table in tables:
            if any(c[1] == 'id' for c in db.execute('PRAGMA table_info("%s")' % table)):
                script.append("SELECT setval(pg_get_serial_sequence('%s', 'id'), COALESCE(MAX(id), 1), MAX(id) IS NOT NULL) FROM %s;"
                              % (table, table))
        script.append('COMMIT;')
        script += ['ANALYZE %s;' % table for table in tables]
        path = os.path.join(folder, 'load.sql')
        with open(path, 'w', encoding='utf-8') as out:
            out.write('\n'.join(script) + '\n')
        print('Copiando %d tablas a %s@%s:%s/%s...' % (len(tables), args.user, args.host, args.port, args.database), flush=True)
        subprocess.run([args.psql, '-X', '-q'] + connection + ['-f', path], check=True)

    if args.dump:
        pg_dump = os.path.join(os.path.dirname(args.psql), 'pg_dump' + os.path.splitext(args.psql)[1])
        command = [pg_dump, '--data-only', '--no-owner', '--no-privileges'] + connection[:-2] + ['-f', args.dump]
        command += ['--exclude-table-data=%s' % t for t in sorted(SEEDED)] + [args.database]
        subprocess.run(command, check=True)
        # a newer pg_dump sets what an older server doesn't know: leave it out
        with open(args.dump, encoding='utf-8') as f:
            lines = [line for line in f if not line.startswith('SET transaction_timeout')]
        with open(args.dump, 'w', encoding='utf-8', newline='\n') as f:
            f.writelines(lines)
        print('%s: %.0f MB' % (args.dump, os.path.getsize(args.dump) / 1e6))
    print('Listo.')


if __name__ == '__main__':
    main()
