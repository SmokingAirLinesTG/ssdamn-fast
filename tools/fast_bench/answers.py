#!/usr/bin/env python3
"""Twelve short questions with one right answer each: seven to work out, five Python functions that have to pass a test.

    answers.py [URL] [MODEL]        URL: http://127.0.0.1:8080 (the default)

A smoke test, too small to rank settings by: kld.sh does that. The model's code runs in a bubblewrap sandbox (`bwrap`) without
network and without your files.
"""
import json
import re
import subprocess
import sys
import urllib.request

FINAL = " Give the final result on the last line as: ANSWER: <value>. Be brief."
QUESTIONS = [
    ("A train leaves at 14:35 and travels 312 km at 78 km/h, stops 25 min midway. Arrival time?", "19:00"),
    ("How many integers from 1 to 1000 are divisible by 3 or 5 but not by 15?", "401"),
    ("What is 347 * 286 - 1999?", "97243"),
    ("IPv4 host 10.37.142.201/21: what is the network address (without the mask)?", "10.37.136.0"),
    ("Base64-decode: c3VkbyAtbA==", "sudo -l"),
    ('Сколько букв "о" в слове "обороноспособность"?', "7"),
    ("Tom is twice as old as Ann was when Tom was as old as Ann is now. Ann is 24. How old is Tom?", "32"),
]
ONLY_CODE = " Only code, no explanation or examples."
FUNCTIONS = [
    ("Write a Python function `f(s)` that returns the length of the longest substring without repeating characters.",
     'assert f("abcabcbb")==3 and f("")==0 and f("dvdf")==3 and f("tmmzuxt")==5'),
    ("Write a Python function `f(intervals)` that merges overlapping intervals (lists [a,b], touching ones merge) and returns them sorted.",
     "assert f([[1,4],[4,5],[8,10],[2,3]])==[[1,5],[8,10]] and f([])==[]"),
    ("Write a Python function `f(expr)` that evaluates an arithmetic string with + - * / parentheses, unary minus and spaces, without eval. Return a float.",
     'assert abs(f("2*(3+4)-5/2")-11.5)<1e-9 and abs(f("-(2+3)*2")+10)<1e-9 and abs(f("8/4/2")-1)<1e-9'),
    ("Write a Python function `f(cidr)` that returns (first usable host, last usable host) as strings for an IPv4 CIDR of /30 or larger, using no imports.",
     'assert tuple(f("192.168.10.77/26"))==("192.168.10.65","192.168.10.126")'),
    ("Write a Python function `f(n)` that returns the n-th number (1-based) whose only prime factors are 2, 3 and 5; f(1)=1.",
     "assert f(1)==1 and f(10)==12 and f(150)==5832"),
]
SANDBOX = ["bwrap", "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib64", "/lib64", "--symlink", "usr/bin", "/bin",
           "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp", "--unshare-all", "--die-with-parent", "timeout", "8", "python3", "-I", "-"]


def main():
    url = (sys.argv[1] if len(sys.argv) > 1 else "http://127.0.0.1:8080").rstrip("/") + "/v1/chat/completions"
    model = sys.argv[2] if len(sys.argv) > 2 else "x"
    tokens = ms = right = 0
    wrong = []

    def ask(prompt, most):
        nonlocal tokens, ms
        body = {"model": model, "messages": [{"role": "user", "content": prompt}], "max_tokens": most, "temperature": 0, "reasoning_effort": "none"}
        request = urllib.request.Request(url, json.dumps(body).encode(), {"Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=300) as r:
            reply = json.load(r)
        tokens += reply["timings"]["predicted_n"]
        ms += reply["timings"]["predicted_ms"]
        return reply["choices"][0]["message"]["content"]

    for question, answer in QUESTIONS:
        found = re.findall(r"ANSWER:\**\s*(.+)", ask(question + FINAL, 420))
        got = found[-1].strip(" *`.") if found else "none"
        if answer in got.replace(",", ""):
            right += 1
        else:
            wrong.append(f"{answer} -> {got[:40]}")
    for question, test in FUNCTIONS:
        text = ask(question + ONLY_CODE, 600)
        block = re.search(r"```(?:python)?\n(.*?)```", text, re.S)
        code = (block.group(1) if block else text) + "\n" + test
        if subprocess.run(SANDBOX, input=code, text=True, capture_output=True).returncode == 0:
            right += 1
        else:
            wrong.append("code: " + question[:70])
    print(f"{right}/{len(QUESTIONS) + len(FUNCTIONS)} right, {tokens / ms * 1000:.1f} tok/s" + (f"; wrong: {wrong}" if wrong else ""))


if __name__ == "__main__":
    main()
