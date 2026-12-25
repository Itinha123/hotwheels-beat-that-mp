#!/usr/bin/env python3
"""
Validador e Simulador UDP 3 Jogadores — BeatThatNet v3 (152 bytes, Zero-Lag Async + Auto-Start)

Modos:
  python test_mp_3p_sim.py --self-test
      Valida empacotamento binario C++ NetPacketV3 (152 bytes), Peer Exchange,
      Host Relay e maquina de estados da Largada Simultanea Automatica.

  python test_mp_3p_sim.py --bot-friends
      Simula Jogador 2 e Jogador 3 via UDP local (127.0.0.1:27888) participando
      da largada automatica e correndo ao lado do Jogador 1!
"""

import argparse
import math
import socket
import struct
import time

NET_MAGIC = 0x48574D50  # 'HWMP'
NET_VERSION = 4

PHASE_MENU_LOADING = 0
PHASE_INTRO_COUNTDOWN = 1
PHASE_WAITING_GRID = 2
PHASE_COUNTDOWN_GO = 3
PHASE_RACING_LIVE = 4
PHASE_LOADING_TRACK = 5

PKT_FLAG_IN_RACE = 1 << 0
PKT_FLAG_RELAYED = 1 << 1
PKT_FLAG_HAS_BOTS = 1 << 2

# NetCarKinematics (96 bytes):
# pos(3f) quat(4f) right(3f) up(3f) fwd(3f) linVel(3f) angVel(3f) realSpeed(1f) boost,gnd,valid,res(4B)
CAR_FMT = "<3f4f3f3f3f3f3ff4B"
ENDPOINT_FMT = "<IHBB"
# Header NetPacketV3 (32 bytes):
# magic(I) version(B) originSlot(B) racePhase(B) flags(B) seq(I) launchToken(I) goRemainingMs(H) raceInstanceId(H) trackOriginP0(3f)
HEADER_FMT = "<IBBBBIIHH3f"
PACKET_SIZE = 152


def pack_car(
    pos=(0.0, 0.0, 0.0),
    quat=(0.0, 0.0, 0.0, 1.0),
    right=(1.0, 0.0, 0.0),
    up=(0.0, 1.0, 0.0),
    fwd=(0.0, 0.0, 1.0),
    lin_vel=(0.0, 0.0, 0.0),
    ang_vel=(0.0, 0.0, 0.0),
    real_speed=0.0,
    boosting=0,
    on_ground=1,
    valid=1,
):
    return struct.pack(
        CAR_FMT,
        *pos,
        *quat,
        *right,
        *up,
        *fwd,
        *lin_vel,
        *ang_vel,
        real_speed,
        boosting,
        on_ground,
        valid,
        0,
    )


def unpack_car(buf):
    vals = struct.unpack(CAR_FMT, buf)
    return {
        "pos": vals[0:3],
        "quat": vals[3:7],
        "right": vals[7:10],
        "up": vals[10:13],
        "fwd": vals[13:16],
        "lin_vel": vals[16:19],
        "ang_vel": vals[19:22],
        "real_speed": vals[22],
        "boosting": vals[23],
        "on_ground": vals[24],
        "valid": vals[25],
    }


def build_packet(
    origin_slot,
    seq,
    race_phase=PHASE_MENU_LOADING,
    flags=0,
    launch_token=0,
    go_remaining_ms=0,
    race_instance_id=1,
    track_origin_p0=(0.0, 0.0, 0.0),
    player_car_bytes=None,
):
    hdr = struct.pack(
        HEADER_FMT,
        NET_MAGIC,
        NET_VERSION,
        origin_slot,
        race_phase,
        flags,
        seq,
        launch_token,
        go_remaining_ms,
        race_instance_id,
        *track_origin_p0,
    )
    peers = b"".join(struct.pack(ENDPOINT_FMT, 0, 0, i + 1, 0) for i in range(3))
    p_car = player_car_bytes if player_car_bytes else pack_car(valid=0)
    pkt = hdr + peers + p_car
    assert len(pkt) == PACKET_SIZE, f"Tamanho invalido: {len(pkt)} != {PACKET_SIZE}"
    return pkt


def parse_packet(data):
    if len(data) != PACKET_SIZE:
        return None
    hdr = struct.unpack(HEADER_FMT, data[:32])
    if hdr[0] != NET_MAGIC or hdr[1] != NET_VERSION:
        return None
    p_car = unpack_car(data[56:152])
    return {
        "origin_slot": hdr[2],
        "race_phase": hdr[3],
        "flags": hdr[4],
        "seq": hdr[5],
        "launch_token": hdr[6],
        "go_remaining_ms": hdr[7],
        "race_instance_id": hdr[8],
        "track_origin_p0": hdr[9:12],
        "player_car": p_car,
    }


def run_self_test():
    assert struct.calcsize(CAR_FMT) == 96, f"CAR_FMT={struct.calcsize(CAR_FMT)}"
    assert struct.calcsize(ENDPOINT_FMT) == 8, f"ENDPOINT_FMT={struct.calcsize(ENDPOINT_FMT)}"
    assert struct.calcsize(HEADER_FMT) == 32, f"HEADER_FMT={struct.calcsize(HEADER_FMT)}"
    assert 32 + 24 + 96 == PACKET_SIZE

    s1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s3 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s1.bind(("127.0.0.1", 0))
        s2.bind(("127.0.0.1", 0))
        s3.bind(("127.0.0.1", 0))
        p1, p2, p3 = s1.getsockname()[1], s2.getsockname()[1], s3.getsockname()[1]

        track_p0 = (240.2, 1.1, 493.9)
        car2 = pack_car(pos=(245.5, 1.2, 725.0), real_speed=64.0, boosting=1, valid=1)
        pkt2 = build_packet(
            origin_slot=2,
            seq=10,
            race_phase=PHASE_WAITING_GRID,
            flags=PKT_FLAG_IN_RACE,
            race_instance_id=3,
            track_origin_p0=track_p0,
            player_car_bytes=car2,
        )
        s2.sendto(pkt2, ("127.0.0.1", p1))

        raw, _ = s1.recvfrom(1024)
        parsed = parse_packet(raw)
        assert parsed is not None
        assert parsed["origin_slot"] == 2
        assert parsed["race_phase"] == PHASE_WAITING_GRID
        assert parsed["seq"] == 10
        assert parsed["race_instance_id"] == 3
        assert abs(parsed["track_origin_p0"][0] - 240.2) < 1e-4
        assert abs(parsed["player_car"]["pos"][0] - 245.5) < 1e-4
        assert parsed["player_car"]["boosting"] == 1

        # Simula Relay do Host (Slot 1 -> Slot 3, offset 7 = flags em NetPacketV3)
        relayed = bytearray(raw)
        relayed[7] |= PKT_FLAG_RELAYED
        s1.sendto(bytes(relayed), ("127.0.0.1", p3))
        raw3, _ = s3.recvfrom(1024)
        parsed3 = parse_packet(raw3)
        assert parsed3["origin_slot"] == 2
        assert (parsed3["flags"] & PKT_FLAG_RELAYED) != 0

        # Simula disparo automatico simultaneo (PHASE_COUNTDOWN_GO, 550ms)
        start_pkt = build_packet(
            origin_slot=1,
            seq=11,
            race_phase=PHASE_COUNTDOWN_GO,
            flags=PKT_FLAG_IN_RACE,
            launch_token=7,
            go_remaining_ms=550,
            track_origin_p0=track_p0,
        )
        s1.sendto(start_pkt, ("127.0.0.1", p2))
        raw_cmd, _ = s2.recvfrom(1024)
        pcmd = parse_packet(raw_cmd)
        assert pcmd["race_phase"] == PHASE_COUNTDOWN_GO
        assert pcmd["launch_token"] == 7
        assert pcmd["go_remaining_ms"] == 550

        # Fase de carregamento (v4): amigo ainda carregando a pista
        load_pkt = build_packet(origin_slot=3, seq=12, race_phase=PHASE_LOADING_TRACK)
        s3.sendto(load_pkt, ("127.0.0.1", p1))
        raw_load, _ = s1.recvfrom(1024)
        pload = parse_packet(raw_load)
        assert pload["race_phase"] == PHASE_LOADING_TRACK
        assert (pload["flags"] & PKT_FLAG_IN_RACE) == 0

        # Versao antiga (v3) deve ser rejeitada pelo parser
        old = bytearray(raw_load)
        old[4] = 3
        assert parse_packet(bytes(old)) is None

        print("[OK] Self-test BeatThatNet v4 aprovado! (152 bytes, fase de carregamento + Auto-Sync Start OK)")
    finally:
        s1.close()
        s2.close()
        s3.close()


def run_bot_friends(host_port, duration_sec):
    sock2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock3 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock2.bind(("127.0.0.1", 0))
    sock3.bind(("127.0.0.1", 0))
    sock2.setblocking(False)
    sock3.setblocking(False)

    host_addr = ("127.0.0.1", host_port)
    print(f"[Sim 3P v3] Conectando Jogador 2 e Jogador 3 virtuais em {host_addr}...")
    print("[Sim 3P v3] Entre em uma corrida no jogo para testar a largada automatica!")

    seq2, seq3 = 1, 1
    host_pkt = None
    t0 = time.monotonic()

    try:
        while (time.monotonic() - t0) < duration_sec:
            for s in (sock2, sock3):
                while True:
                    try:
                        data, _ = s.recvfrom(1024)
                        p = parse_packet(data)
                        if p and p["origin_slot"] == 1:
                            host_pkt = p
                    except BlockingIOError:
                        break

            t = time.monotonic() - t0
            if host_pkt and (host_pkt["flags"] & PKT_FLAG_IN_RACE) and host_pkt["player_car"]["valid"]:
                host_car = host_pkt["player_car"]
                track_p0 = host_pkt["track_origin_p0"]
                phase = PHASE_RACING_LIVE if host_pkt["race_phase"] == PHASE_RACING_LIVE else PHASE_WAITING_GRID

                px, py, pz = host_car["pos"]
                rx, ry, rz = host_car["right"]
                fx, fy, fz = host_car["fwd"]
                lead2 = (5.0 + 3.0 * math.sin(t * 1.4)) if phase == PHASE_RACING_LIVE else 0.0
                lead3 = (6.5 + 3.0 * math.cos(t * 1.2)) if phase == PHASE_RACING_LIVE else -4.0
                pos2 = (px - rx * 3.2 + fx * lead2, py + 0.05, pz - rz * 3.2 + fz * lead2)
                pos3 = (px + rx * 3.2 + fx * lead3, py + 0.05, pz + rz * 3.2 + fz * lead3)

                c2 = pack_car(
                    pos=pos2,
                    quat=host_car["quat"],
                    right=host_car["right"],
                    up=host_car["up"],
                    fwd=host_car["fwd"],
                    lin_vel=host_car["lin_vel"],
                    real_speed=host_car["real_speed"],
                    boosting=1 if (phase == PHASE_RACING_LIVE and int(t) % 5 == 0) else 0,
                    valid=1,
                )
                c3 = pack_car(
                    pos=pos3,
                    quat=host_car["quat"],
                    right=host_car["right"],
                    up=host_car["up"],
                    fwd=host_car["fwd"],
                    lin_vel=host_car["lin_vel"],
                    real_speed=host_car["real_speed"],
                    boosting=1 if (phase == PHASE_RACING_LIVE and int(t + 2) % 5 == 0) else 0,
                    valid=1,
                )
                p2 = build_packet(2, seq2, race_phase=phase, flags=PKT_FLAG_IN_RACE, track_origin_p0=track_p0, player_car_bytes=c2)
                p3 = build_packet(3, seq3, race_phase=phase, flags=PKT_FLAG_IN_RACE, track_origin_p0=track_p0, player_car_bytes=c3)
            else:
                p2 = build_packet(2, seq2, race_phase=PHASE_MENU_LOADING, flags=0)
                p3 = build_packet(3, seq3, race_phase=PHASE_MENU_LOADING, flags=0)

            seq2 += 1
            seq3 += 1
            sock2.sendto(p2, host_addr)
            sock3.sendto(p3, host_addr)
            time.sleep(1.0 / 64.0)
    finally:
        sock2.close()
        sock3.close()


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--bot-friends", action="store_true")
    ap.add_argument("--port", type=int, default=27888)
    ap.add_argument("--duration", type=int, default=180)
    args = ap.parse_args()

    if args.bot_friends:
        run_bot_friends(args.port, args.duration)
    else:
        run_self_test()
