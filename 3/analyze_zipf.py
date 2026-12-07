#!/usr/bin/env python3
"""Построение графика Ципфа и аппроксимация f(r)=c/r^s."""
import argparse
import json
from pathlib import Path

import numpy as np
import matplotlib.pyplot as plt


def load_freq_tsv(path: Path, max_rows=None):
    ranks, freqs, terms = [], [], []
    with path.open(encoding="utf-8") as f:
        header = f.readline()
        for i, line in enumerate(f):
            if max_rows and i >= max_rows:
                break
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 3:
                continue
            term, freq, rank = parts[0], int(parts[1]), int(parts[2])
            terms.append(term)
            freqs.append(freq)
            ranks.append(rank)
    return np.array(ranks), np.array(freqs, dtype=float), terms


def fit_zipf(ranks, freqs, use_top=5000):
    """Линейная регрессия в log-log: log f = log c - s log r."""
    n = min(use_top, len(ranks))
    r = ranks[:n].astype(float)
    f = freqs[:n]
    # отбросить нули
    mask = (r > 0) & (f > 0)
    x = np.log(r[mask])
    y = np.log(f[mask])
    A = np.vstack([np.ones_like(x), -x]).T  # y = logc - s x
    coef, _, _, _ = np.linalg.lstsq(A, y, rcond=None)
    log_c, s = coef[0], coef[1]
    c = float(np.exp(log_c))
    return c, float(s)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("results_dir")
    ap.add_argument("--out", default=None)
    args = ap.parse_args()
    res = Path(args.results_dir)
    out = Path(args.out or args.results_dir)
    out.mkdir(parents=True, exist_ok=True)

    ranks, freqs, terms = load_freq_tsv(res / "term_freq.tsv")
    c, s = fit_zipf(ranks, freqs)
    zipf_pred = c / np.power(ranks.astype(float), s)

    # график
    plt.figure(figsize=(9, 6))
    plt.loglog(ranks, freqs, ".", markersize=2, alpha=0.5, label="empirical")
    plt.loglog(ranks, zipf_pred, "-", linewidth=2, label=f"Zipf: c/r^s, c={c:.2f}, s={s:.3f}")
    plt.xlabel("rank r")
    plt.ylabel("frequency f")
    plt.title("Zipf's law (CS corpus)")
    plt.legend()
    plt.grid(True, which="both", ls=":", alpha=0.4)
    fig_path = out / "zipf.png"
    plt.tight_layout()
    plt.savefig(fig_path, dpi=150)
    plt.close()

    stats_path = res / "stats.json"
    stats = json.loads(stats_path.read_text(encoding="utf-8")) if stats_path.exists() else {}
    stats["zipf_c"] = c
    stats["zipf_s"] = s
    stats["top10"] = [{"term": terms[i], "freq": int(freqs[i])} for i in range(min(10, len(terms)))]
    (out / "stats.json").write_text(json.dumps(stats, ensure_ascii=False, indent=2), encoding="utf-8")

    # краткий markdown-фрагмент для отчёта
    md = []
    md.append("## Автоматические результаты\n")
    md.append(f"- Документов: **{stats.get('documents')}**")
    md.append(f"- Токенов: **{stats.get('token_count')}**")
    md.append(f"- Средняя длина токена: **{stats.get('avg_token_length'):.3f}**" if stats.get("avg_token_length") else "")
    md.append(f"- Уникальных терминов: **{stats.get('unique_terms')}**")
    md.append(f"- Уникальных стем: **{stats.get('unique_stems')}**")
    md.append(f"- Время: **{stats.get('elapsed_ms'):.1f} ms**")
    md.append(f"- Скорость: **{stats.get('speed_kb_per_sec'):.1f} КБ/с**")
    md.append(f"- Zipf: c={c:.4f}, s={s:.4f}")
    md.append(f"\n![]({fig_path.name})\n")
    (out / "auto_results.md").write_text("\n".join(md), encoding="utf-8")
    print(json.dumps({"zipf_c": c, "zipf_s": s, "figure": str(fig_path)}, indent=2))


if __name__ == "__main__":
    main()