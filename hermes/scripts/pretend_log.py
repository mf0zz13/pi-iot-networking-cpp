"""An invented session log of a reader, for the tests: the tables, columns and answers that trial.py reads, in the form in which Hermes 1.0.6 writes them.
Copied from the shape of real logs on 30 December 2026. If Hermes changes it, trial.py says "no verdict", and this file has to follow."""
import json, pathlib, sqlite3, time, uuid

def whole(path, first=1, last=None, cut=None):
    """What read_file answers: numbered lines. first, last: only these. cut: the tool stops after this line and says so."""
    lines = path.read_text().splitlines(); end = min(x for x in (last, cut, len(lines)) if x is not None)
    r = {"content": "\n".join(f"{n}|{lines[n - 1]}" for n in range(first, end + 1)), "total_lines": len(lines), "truncated": end < len(lines)}
    return "read_file", {"path": str(path)}, r

def shell(command, output): return "terminal", {"command": command}, {"output": output, "exit_code": 0, "error": None}

def everything(room): return [whole(p) for p in sorted((pathlib.Path(room) / "read").iterdir())]

def write(profiles, who, room, calls, start=None, finished=True, ended=True, parent=None):
    """Add one session to the log of this reader and return its id. calls: from whole() and shell(). An answer that is a string goes in as it is."""
    db_file = pathlib.Path(profiles) / f"course-{who}/state.db"; db_file.parent.mkdir(parents=True, exist_ok=True); name = "local-" + uuid.uuid4().hex; start = start or time.time()
    db = sqlite3.connect(db_file)
    db.execute("create table if not exists sessions (id text primary key, parent_session_id text, started_at real not null, ended_at real, cwd text)")
    db.execute("create table if not exists messages (id integer primary key autoincrement, session_id text not null, role text not null, content text, tool_call_id text, tool_calls text, tool_name text, timestamp real not null)")
    db.execute("insert into sessions values (?, ?, ?, ?, ?)", (name, parent, start, start + 1 if ended else None, str(room)))
    for tool, asked, answer in [*calls, *([("kanban_complete", {"summary": "Student files submitted."}, {"ok": True})] if finished else [])]:
        call = "call_" + uuid.uuid4().hex
        db.execute("insert into messages (session_id, role, tool_calls, timestamp) values (?, 'assistant', ?, ?)", (name, json.dumps([{"id": call, "type": "function", "function": {"name": tool, "arguments": json.dumps(asked)}}]), start))
        db.execute("insert into messages (session_id, role, content, tool_call_id, tool_name, timestamp) values (?, 'tool', ?, ?, ?, ?)", (name, answer if isinstance(answer, str) else json.dumps(answer), call, tool, start))
    db.commit(); db.close(); return name
