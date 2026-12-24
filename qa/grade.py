#!/usr/bin/env python3
"""grade.py NN answers.json  ->  score, split by kind. answers.json maps question id to option index."""
import json, sys, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
def grade(nn, path):
    quiz = json.load(open(root / f"content/m{nn}/quiz.json")); quiz = quiz["questions"] if isinstance(quiz, dict) else quiz
    a = {str(k): v for k, v in json.load(open(path)).items()}; kinds = {}; wrong = []
    for q in quiz:
        ok = a.get(str(q["id"])) == q["answer"]; k = kinds.setdefault(q["kind"], [0, 0]); k[0] += ok; k[1] += 1
        if not ok: wrong.append(q["id"])
    return {"module": nn, "score": sum(k[0] for k in kinds.values()), "of": len(quiz), "kinds": kinds, "wrong": wrong}
if __name__ == "__main__": print(json.dumps(grade(sys.argv[1], sys.argv[2])))
