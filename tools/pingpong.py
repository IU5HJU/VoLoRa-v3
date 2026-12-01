#!/usr/bin/env python3
"""Ping-pong: le DECISIONI di uno slot, come funzioni pure (le usano tools/sim_ripetitori_frame.py e il firmware C++ firmware/v3/src/pingpong.h, con vettori da tools/gen_vettori_firmware.py).
Un blocco = un frame DATA (k pezzi). `owner[p]` = ripetitore che rilancia il blocco p; `group[j]` = 0/1 il gruppo del ripetitore j (pari/dispari nell'elenco del GRUPPO)."""


def owners_dyn(K, alive, group, s_know):
    """Proprietario di ogni blocco fra i ripetitori vivi: di preferenza uno del gruppo del blocco che lo ha gia' (riserva nel gruppo), poi uno del gruppo, poi un altro che lo ha. -1 se nessuno."""
    out = []
    for p in range(K):
        g = p % 2
        c1 = [j for j in alive if group[j] == g and p in s_know[j]]
        c2 = [j for j in alive if group[j] == g]
        c3 = [j for j in alive if p in s_know[j]]
        cand = c1 or c2 or c3 or list(alive)
        out.append(cand[(p // 2) % len(cand)] if cand else -1)
    return out


def select_slot(K, owner, group, alive, s_know, r_know, held, sent_s, sent_r, rr, overlap, slot_in_win):
    """Lo slot `slot_in_win` della finestra: il blocco che S manda (p_s) e il ripetitore che manda a D con il suo blocco (tx = (j, p)), e il nuovo turno `rr` dei due gruppi.
    Nello slot ascolta il gruppo a = slot % 2: S manda un blocco di un ripetitore di quel gruppo che non ce l'ha; un ripetitore dell'altro gruppo manda a D un blocco suo che ha e che D non ha.
    Senza sovrapposizione (S e ripetitori si coprirebbero) i due non parlano insieme: S per due slot, poi i ripetitori per due."""
    a = slot_in_win % 2
    rr = list(rr)
    p_s = None
    for p in range(K):
        j = owner[p]
        if j >= 0 and group[j] == a and p not in s_know[j] and (p, j) not in sent_s:
            p_s = p
            break
    tx = None
    cand = [j for j in sorted(alive) if group[j] != a]
    for k in range(len(cand)):
        j = cand[(rr[1 - a] + k) % len(cand)]
        ps = [p for p in sorted(held[j]) if owner[p] == j and p not in r_know and (p, j) not in sent_r]
        if ps:
            tx = (j, ps[0])
            rr[1 - a] = (rr[1 - a] + k + 1) % len(cand)
            break
    if not overlap and p_s is not None and tx is not None:
        if slot_in_win % 4 < 2:
            tx = None
        else:
            p_s = None
    return p_s, tx, rr


def select_slot_clock(K, owner, group, alive, s_know, r_know, held, sent_s, sent_r, overlap, slot_in_win):
    """Variante A (da decidere): il turno dei ripetitori viene SOLO dall'orologio e dall'elenco del GRUPPO, senza sapere cosa hanno gli altri: nello slot ascolta il gruppo
    a = slot % 2; il ripetitore dell'altro gruppo di turno e' quello di posizione (slot // 2) % n fra i vivi di quel gruppo; se non ha nulla da mandare lo slot resta vuoto.
    S sceglie il suo blocco come prima (conosce le HAVE)."""
    a = slot_in_win % 2
    p_s = None
    for p in range(K):
        j = owner[p]
        if j >= 0 and group[j] == a and p not in s_know[j] and (p, j) not in sent_s:
            p_s = p
            break
    tx = None
    mem = [j for j in sorted(alive) if group[j] != a]
    if mem:
        j = mem[(slot_in_win // 2) % len(mem)]
        ps = [p for p in sorted(held[j]) if owner[p] == j and p not in r_know and (p, j) not in sent_r]
        if ps:
            tx = (j, ps[0])
    if not overlap and p_s is not None and tx is not None:
        if slot_in_win % 4 < 2:
            tx = None
        else:
            p_s = None
    return p_s, tx


def idle_limit(alive, group):
    """Slot vuoti di fila dopo i quali la finestra si chiude: un giro completo di turni del gruppo piu' numeroso (ogni ripetitore ha avuto il suo turno), almeno 2."""
    n = [sum(1 for j in alive if group[j] == g) for g in (0, 1)]
    return max(2, 2 * max(n))
