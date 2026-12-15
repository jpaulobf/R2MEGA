"""Executa os vetores SingleStepTests v1 e escreve uma linha por opcode.

Uso reproduzível e critérios de comparação no README.md.
"""

import argparse
import base64
from collections import Counter
import csv
from dataclasses import dataclass, field
import gzip
import hashlib
import json
from pathlib import Path
import struct
import subprocess
from zipfile import ZipFile
import zlib


REGISTERS = tuple(f"d{i}" for i in range(8)) + tuple(f"a{i}" for i in range(7)) + (
    "usp", "ssp", "sr", "pc",
)
TRANSACTION_KINDS = ("n", "r", "w", "t", "re", "we")
MAME_KINDS = ("n", "w", "r", "t", "re", "we")
DIFFERENCES = ("registradores", "sr", "pc_prefetch", "memoria",
               "ciclos", "barramento", "execucao", "stop")
SOURCES = ("680x0", "mame")


class MameVectors:
    def __init__(self, content):
        self.content = content
        self.offset = 0

    def read(self, fmt):
        fmt = "<" + fmt
        values = struct.unpack_from(fmt, self.content, self.offset)
        self.offset += struct.calcsize(fmt)
        return values

    def section(self, marker):
        _, kind = self.read("II")
        if kind != marker:
            raise ValueError(f"seção binária inválida em {self.offset - 8:#x}")

    def snapshot(self):
        self.section(0x01234567)
        state = dict(zip(REGISTERS, self.read("19I")))
        state["pc"] = (state["pc"] - 4) & 0xffffffff
        state["prefetch"] = self.read("2I")
        count, = self.read("I")
        state["ram"] = []
        for _ in range(count):
            address, word = self.read("IH")
            state["ram"].extend(((address, word >> 8), (address + 1, word & 0xff)))
        return state

    def cases(self):
        marker, count = self.read("II")
        if marker != 0x1A3F5D71:
            raise ValueError("cabeçalho binário inválido")
        for _ in range(count):
            self.section(0xABC12367)
            self.section(0x89ABCDEF)
            size, = self.read("I")
            name, = self.read(f"{size}s")
            initial, final = self.snapshot(), self.snapshot()
            self.section(0x456789AB)
            cycles, count = self.read("2I")
            transactions = []
            for _ in range(count):
                kind, duration = self.read("BI")
                if kind == 0:
                    transactions.append(("n", duration))
                else:
                    fc, address, data, uds, lds = self.read("5I")
                    size = uds + lds
                    if size == 1:
                        address += lds
                        data = (data >> 8) if uds else (data & 0xff)
                    transactions.append((MAME_KINDS[kind], duration, fc, address,
                                         ".w" if size == 2 else ".b", data))
            yield dict(name=name.decode("utf-8"), initial=initial, final=final,
                       length=cycles, transactions=transactions)
        if self.offset != len(self.content):
            raise ValueError("dados após o último vetor binário")


def read_cases(archive, name, source):
    if source == "mame":
        yield from MameVectors(archive.read(name)).cases()
    else:
        with archive.open(name) as compressed, gzip.GzipFile(fileobj=compressed) as plain:
            yield from json.load(plain)


def opcode_map(archive):
    name, = (name for name in archive.namelist() if name.endswith("/map/68000.official.json"))
    with archive.open(name) as file:
        entries = {int(key, 16): value for key, value in json.load(file).items()}
    if entries.keys() != set(range(65536)):
        raise ValueError("o mapa deve cobrir as 65.536 palavras")
    # A tabela upstream omite a instrução ILLEGAL, definida no manual Motorola.
    entries[0x4afc] = "ILLEGAL"
    return entries


def normalized_transactions(transactions):
    result = []
    for kind, duration, *access in transactions:
        if kind == "n":
            if result and result[-1][0] == 0:
                result[-1][1] += duration
            else:
                result.append([0, duration, 0, 0, 0, 0])
            continue
        fc, address, size, data = access
        if kind in ("re", "we"):
            data = 0  # Sem AS, a transação não tem dado válido.
        result.append([TRANSACTION_KINDS.index(kind), duration, fc, address,
                       2 if size == ".w" else 1, data])
    return result


def append_case(batch, case, stop):
    values = [case["length"], int(stop)]
    for snapshot_name in ("initial", "final"):
        snapshot = case[snapshot_name]
        values.extend(snapshot[reg] for reg in REGISTERS)
        values.extend(snapshot["prefetch"])
        values.append(len(snapshot["ram"]))
        for address, data in snapshot["ram"]:
            values.extend((address, data))
    trace = normalized_transactions(case["transactions"])
    values.append(len(trace))
    for transaction in trace:
        values.extend(transaction)
    batch.extend(struct.pack(f"<{len(values)}I", *values))


@dataclass
class Result:
    passed: Counter = field(default_factory=Counter)
    failed: Counter = field(default_factory=Counter)
    skipped: Counter = field(default_factory=Counter)
    differences: int = 0
    first_failure: str = ""


def group_name(name):
    return Path(name).name.rsplit(".json.", 1)[0]


def run_suite(runner, archive, source, results, selected, groups, baseline, reference):
    regressions = 0
    pattern = ".json.bin" if source == "mame" else ".json.gz"
    files = sorted(name for name in archive.namelist() if "/v1/" in name and name.endswith(pattern))
    if not files:
        raise ValueError(f"nenhum vetor {source} v1 no arquivo")
    missing = groups.difference(map(group_name, files))
    if missing:
        raise ValueError(f"grupos ausentes em {source}: {sorted(missing)}")
    for name in files:
        if groups and group_name(name) not in groups:
            continue
        batch = bytearray()
        cases = []
        for case in read_cases(archive, name, source):
            opcode = case["initial"]["prefetch"][0]
            if selected and opcode not in selected:
                continue
            # O MAME v1 documenta temporização incorreta de TAS em memória.
            # O mesmo README aponta TRAPV: confira cada expectativa contra V.
            inconsistent_trap = (opcode == 0x4e76 and source == "mame" and
                                 bool(case["initial"]["sr"] & 2) != (case["length"] == 34))
            if (not case["length"] or inconsistent_trap or
                    (source == "mame" and 0x4ad0 <= opcode <= 0x4af9)):
                results[opcode].skipped[source] += 1
                continue
            stop = opcode == 0x4e72 and case["length"] == 4
            if source == "mame" and stop:
                # A microprogramação deixa m_au e a fila intactos enquanto a CPU espera.
                case["final"]["pc"] = (case["initial"]["pc"] + 4) & 0xffffffff
            append_case(batch, case, stop)
            cases.append((opcode, case["name"]))
        if not cases:
            continue
        run = subprocess.run([runner], input=batch, stdout=subprocess.PIPE, check=True)
        if len(run.stdout) != len(cases):
            raise ValueError(f"resposta incompleta do runner para {name}")
        key = f"{source}/{Path(name).name}"
        digest = hashlib.sha256(batch).hexdigest()
        baseline[key] = dict(sha256=digest, cases=len(cases))
        if any(run.stdout):
            baseline[key]["flags"] = base64.b64encode(zlib.compress(run.stdout, 9)).decode("ascii")
        previous = bytes(len(cases))
        if reference is not None:
            entry = reference.get(key, {})
            if entry.get("sha256") != digest or entry.get("cases") != len(cases):
                raise ValueError(f"vetores diferentes da referência em {key}")
            if "flags" in entry:
                previous = zlib.decompress(base64.b64decode(entry["flags"]))
                if len(previous) != len(cases):
                    raise ValueError(f"referência incompleta para {key}")
        for (opcode, case_name), flags, old in zip(cases, run.stdout, previous):
            if reference is not None and flags & ~old:
                regressions += 1
                if regressions <= 10:
                    print(f"Regressão {key}: {case_name} ({old:#04x} -> {flags:#04x})")
            result = results[opcode]
            if flags:
                result.failed[source] += 1
                result.differences |= flags
                if not result.first_failure:
                    result.first_failure = f"{source}/{Path(name).name}: {case_name}"
            else:
                result.passed[source] += 1
    return regressions


def write_matrix(path, mapping, results):
    counts = Counter()
    with path.open("w", encoding="utf-8", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(("opcode", "instrucao", "classe", "resultado", "executados",
                         "aprovados", "divergentes", "ignorados",
                         *(f"{source}_{status}" for source in SOURCES
                           for status in ("aprovados", "divergentes", "ignorados")),
                         "campos_divergentes", "primeiro_caso_divergente"))
        for opcode in range(65536):
            instruction = mapping[opcode]
            category = "legal"
            if instruction == "None":
                category = {0xa: "linha_a", 0xf: "linha_f"}.get(opcode >> 12, "reservado")
                instruction = ""
            result = results[opcode]
            passed, failed, skipped = map(sum, (result.passed.values(), result.failed.values(),
                                               result.skipped.values()))
            status = "divergente" if failed else "aprovado" if passed else "sem_vetores"
            counts[category, status] += 1
            differences = [name for bit, name in enumerate(DIFFERENCES)
                           if result.differences & (1 << bit)]
            writer.writerow((f"{opcode:04x}", instruction, category, status, passed + failed,
                             passed, failed, skipped,
                             *(counter[source] for source in SOURCES
                               for counter in (result.passed, result.failed, result.skipped)),
                             "|".join(differences), result.first_failure))
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runner", required=True, type=Path)
    parser.add_argument("--680x0", required=True, type=Path, dest="vectors_680x0")
    parser.add_argument("--mame", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--save-baseline", type=Path)
    mode.add_argument("--check-baseline", type=Path)
    parser.add_argument("--group", action="append", help="grupo de vetores, como Bcc (repetível)")
    parser.add_argument("--opcode", action="append", type=lambda value: int(value, 16),
                        help="executa apenas o opcode hexadecimal indicado (repetível)")
    args = parser.parse_args()
    if any(not 0 <= opcode <= 0xffff for opcode in args.opcode or ()):
        parser.error("--opcode deve estar entre 0000 e ffff")

    groups = set(args.group or ())
    if args.save_baseline and (args.opcode or groups):
        parser.error("salvar a referência exige a matriz completa")
    if args.check_baseline and args.opcode:
        parser.error("use --group para comparar grupos completos com a referência")
    reference = json.loads(args.check_baseline.read_text()) if args.check_baseline else None
    if args.check_baseline and not isinstance(reference, dict):
        parser.error("referência inválida")
    if reference is not None and groups:
        reference = {key: value for key, value in reference.items() if group_name(key) in groups}
    baseline = {}
    regressions = 0
    results = [Result() for _ in range(65536)]
    with ZipFile(args.vectors_680x0) as vectors_680x0, ZipFile(args.mame) as mame:
        mapping = opcode_map(vectors_680x0)
        for source, archive in zip(SOURCES, (vectors_680x0, mame)):
            print(f"{source}: {archive.comment.decode('ascii', errors='replace')}", flush=True)
            regressions += run_suite(args.runner.resolve(), archive, source, results,
                                     set(args.opcode or ()), groups, baseline, reference)
            print(f"{source}: {sum(r.passed[source] for r in results)} aprovados, "
                  f"{sum(r.failed[source] for r in results)} divergentes, "
                  f"{sum(r.skipped[source] for r in results)} ignorados")
    counts = write_matrix(args.output, mapping, results)
    for (category, status), count in sorted(counts.items()):
        print(f"{category}, {status}: {count}")
    print(f"Casos aprovados: {sum(sum(r.passed.values()) for r in results)}")
    print(f"Casos divergentes: {sum(sum(r.failed.values()) for r in results)}")
    print(f"Casos ignorados: {sum(sum(r.skipped.values()) for r in results)}")
    if args.save_baseline:
        args.save_baseline.write_text(json.dumps(baseline, indent=2, sort_keys=True) + "\n")
    if reference is not None:
        if baseline.keys() != reference.keys():
            raise ValueError("conjunto de arquivos diferente da referência")
        print(f"Regressões: {regressions}")
        if regressions:
            raise SystemExit(1)


if __name__ == "__main__":
    main()
