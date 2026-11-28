#!/usr/bin/env python3
"""Round 57: the quit guard's detour keeps the game's arguments (src/quit_guard_thunk.S).

Disassembles the assembled thunk (an object file, or objdump text with --text) and follows it instruction by
instruction from its entry to its jump to the original: which value each of RCX, RDX, R8, R9 and XMM0-XMM3 holds (the
caller's, or something else), what each stack slot holds, and where RSP is. A call clobbers every volatile register
(Windows x64: RAX, RCX, RDX, R8-R11, XMM0-XMM5). Exit 0 only when the thunk ends in an indirect jump with RSP back
at its entry value and all eight argument registers holding the caller's values, and its one call is to
tfp_quit_release_work with RSP 16-byte aligned (the entry RSP is 8 past a multiple of 16: the caller's call pushed its
return address) and the 32-byte shadow space above RSP holding none of the saved values. Any instruction it does not model that names a tracked register is taken as a write to it."""
import argparse
import re
import shutil
import subprocess
import sys

ARGS = ["rcx", "rdx", "r8", "r9", "xmm0", "xmm1", "xmm2", "xmm3"]
VOLATILE = ["rax", "rcx", "rdx", "r8", "r9", "r10", "r11"] + [f"xmm{i}" for i in range(6)]
ALIASES = {"ecx": "rcx", "cx": "rcx", "cl": "rcx", "ch": "rcx", "edx": "rdx", "dx": "rdx", "dl": "rdx", "dh": "rdx",
           "r8d": "r8", "r8w": "r8", "r8b": "r8", "r9d": "r9", "r9w": "r9", "r9b": "r9"}
LINE = re.compile(r"^\s*([0-9a-f]+):\s+(?:[0-9a-f]{2} )+\s*\t?([a-z0-9]+)\s*(.*)$")


def objdump_text(path):
    for tool in ("x86_64-w64-mingw32-objdump", "llvm-objdump", "objdump"):
        if shutil.which(tool):
            run = subprocess.run([tool, "-dr", path], capture_output=True, text=True)
            if run.returncode == 0 and "tfp_quit_release_thunk" in run.stdout:
                return run.stdout
    raise SystemExit("check_quit_thunk: no objdump could read " + path)


def instructions(text, symbol):
    out, inside, reloc_call = [], False, None
    for raw in text.splitlines():
        if re.match(r"^[0-9a-f]+ <" + re.escape(symbol) + r">:", raw.strip()):
            inside = True
            continue
        if inside and re.match(r"^[0-9a-f]+ <", raw.strip()):
            break
        if not inside:
            continue
        if "R_X86_64" in raw or "IMAGE_REL_AMD64" in raw:
            target = raw.split()[-1]
            if out:
                out[-1]["reloc"] = re.sub(r"[-+].*$", "", target)
            continue
        m = LINE.match(raw)
        if not m:
            continue
        mnemonic, operands = m.group(2), m.group(3).split("#")[0].strip()
        if mnemonic in ("pushq", "popq", "subq", "addq", "jmpq", "callq", "retq"):
            mnemonic = mnemonic[:-1]
        operands = operands.replace("\t", " ")
        out.append({"mnemonic": mnemonic, "operands": [o.strip() for o in split_operands(operands)], "text": raw.strip(), "reloc": None})
    return out


def split_operands(text):
    parts, depth, current = [], 0, ""
    for ch in text:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append(current)
            current = ""
        else:
            current += ch
    if current.strip():
        parts.append(current)
    return parts


def reg(operand):
    name = operand.strip().lstrip("%").lower()
    return ALIASES.get(name, name) if operand.strip().startswith("%") else None


def rsp_slot(operand, rsp):
    m = re.fullmatch(r"(-?0x[0-9a-f]+|-?\d+)?\(%rsp\)", operand.strip())
    if not m:
        return None
    return rsp + (int(m.group(1), 0) if m.group(1) else 0)


def check(code):
    """Returns a list of problems (empty: the thunk keeps every argument)."""
    regs = {r: "caller " + r for r in ARGS}
    stack, rsp, problems, calls = {}, 0, [], []
    for ins in code:
        m, ops = ins["mnemonic"], ins["operands"]
        if m == "push":
            rsp -= 8
            stack[rsp] = regs.get(reg(ops[0]), "other")
        elif m == "pop":
            r = reg(ops[0])
            value = stack.get(rsp, "other")
            rsp += 8
            if r in regs or r in ARGS:
                regs[r] = value
        elif m in ("sub", "add") and len(ops) == 2 and reg(ops[1]) == "rsp" and ops[0].startswith("$"):
            rsp += (-1 if m == "sub" else 1) * int(ops[0][1:], 0)
        elif m in ("movdqu", "movdqa", "movups", "movaps") and len(ops) == 2:
            src, dst = ops
            if reg(src) and rsp_slot(dst, rsp) is not None:
                stack[rsp_slot(dst, rsp)] = regs.get(reg(src), "other")
            elif reg(dst) and rsp_slot(src, rsp) is not None:
                if reg(dst) in ARGS:
                    regs[reg(dst)] = stack.get(rsp_slot(src, rsp), "other")
            elif reg(dst) in ARGS:
                regs[reg(dst)] = "other"
        elif m in ("call",):
            calls.append(ins.get("reloc") or (ops[0] if ops else "?"))
            if (8 + rsp) % 16:
                problems.append(f"RSP is {rsp:+d} from its entry at the call: not 16-byte aligned (Windows x64 needs it aligned "
                                "before a call; the entry RSP is 8 past a multiple of 16)")
            kept = [hex(slot - rsp) for slot, value in stack.items() if rsp <= slot < rsp + 32 and value.startswith("caller ")]
            if kept:
                problems.append("a saved value lies in the callee's 32-byte shadow space at the call (offsets " + ", ".join(kept) + ")")
            for r in VOLATILE:
                if r in regs:
                    regs[r] = "clobbered by the call"
        elif m in ("jmp",):
            if not ops or not ops[0].startswith("*"):
                problems.append("the thunk ends in a direct jump, not the jump through the original's pointer: " + ins["text"])
            if rsp != 0:
                problems.append(f"RSP is {rsp:+d} from its entry value at the jump (the original would see a moved stack)")
            for r in ARGS:
                if regs[r] != "caller " + r:
                    problems.append(f"{r.upper()} at the jump holds {regs[r]}, not the caller's {r.upper()}")
            if calls != ["tfp_quit_release_work"]:
                problems.append(f"the thunk's calls are {calls}, not one call of tfp_quit_release_work")
            return problems
        elif m in ("ret", "retq"):
            return problems + ["the thunk returns instead of jumping to the original"]
        else:
            # anything else: a write to its last operand when that is a tracked register
            if ops and reg(ops[-1]) in ARGS:
                regs[reg(ops[-1])] = "written by " + ins["text"].split(":", 1)[-1].strip()
    return problems + ["no jump to the original found"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", help="the assembled thunk (an object file), or objdump output with --text")
    parser.add_argument("--text", action="store_true", help="the path is objdump's -dr output")
    parser.add_argument("--symbol", default="tfp_quit_release_thunk")
    args = parser.parse_args()
    text = open(args.path).read() if args.text else objdump_text(args.path)
    code = instructions(text, args.symbol)
    if not code:
        print(f"check_quit_thunk: {args.symbol} not found")
        return 2
    problems = check(code)
    if problems:
        for p in problems:
            print("check_quit_thunk: FAILED " + p)
        return 1
    print(f"check_quit_thunk: {len(code)} instructions: RCX, RDX, R8, R9 and XMM0-XMM3 reach the original's jump as the caller "
          "passed them; RSP back at its entry; one call (tfp_quit_release_work), RSP aligned and the shadow space free at it")
    return 0


if __name__ == "__main__":
    sys.exit(main())
