#!/usr/bin/env python3
"""
Validador e Simulador UDP 3 Jogadores — BeatThatNet v5 (BeatThatMod v4.0, 244 bytes, 100 Hz)

Modos:
  python test_mp_3p_sim.py --self-test
      Valida empacotamento binario C++ NetPacketV5 (244 bytes), carro/pintura/nome Radmin,
      Host Relay, deduplicacao de armas PvP e matematica de projecao 3D->2D.

  python test_mp_3p_sim.py --bot-friends
      Simula Jogador 2 e Jogador 3 via UDP local (127.0.0.1:27888) a 100 Hz com carros,
      pinturas e nomes personalizados!
"""

import argparse
import math
import socket
import struct
import time

NET_MAGIC = 0x48574D50  # 'HWMP'
NET_VERSION = 5

PHASE_MENU_LOADING = 0
PHASE_INTRO_COUNTDOWN = 1
PHASE_WAITING_GRID = 2
PHASE_COUNTDOWN_GO = 3
PHASE_RACING_LIVE = 4
PHASE_LOADING_TRACK = 5

PKT_FLAG_IN_RACE = 1 << 0
PKT_FLAG_RELAYED = 1 << 1
PKT_FLAG_HAS_BOTS = 1 << 2

CAR_META_VALID = 1 << 0

# NetCarKinematics (96 bytes)
CAR_FMT = "<3f4f3f3f3f3f3ff4B"
# NetEndpointInfo (8 bytes)
ENDPOINT_FMT = "<IHBB"
# Header NetPacketV5 (32 bytes)
HEADER_FMT = "<IBBBBIIHH3f"
# CarMeta (8 bytes): selectedCarId(i) selectedSkinIdx(B) carMetaFlags(B) carMetaReserved(H)
CAR_META_FMT = "<iBBH"
# PlayerName (24 bytes)
NAME_FMT = "<24s"
# NetWeaponHitEvent (60 bytes): hitSeq(I) attackerSlot(B) targetSlot(B) reservedHit(H) rawParams(52s)
HIT_FMT = "<IBBH52s"

PACKET_SIZE = 244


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


def encode_name(name):
    raw = name.encode("cp1252", errors="ignore")[:23]
    return raw.ljust(24, b"\x00")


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
    selected_car_id=0,
    selected_skin_idx=0,
    car_meta_flags=0,
    player_name="",
    hit_seq=0,
    hit_attacker=0,
    hit_target=0,
    hit_params=None,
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
    car_meta = struct.pack(CAR_META_FMT, selected_car_id, selected_skin_idx, car_meta_flags, 0)
    name_bytes = struct.pack(NAME_FMT, encode_name(player_name))
    hp = (hit_params if hit_params else b"")[:52].ljust(52, b"\x00")
    hit = struct.pack(HIT_FMT, hit_seq, hit_attacker, hit_target, 0, hp)

    pkt = hdr + peers + p_car + car_meta + name_bytes + hit
    assert len(pkt) == PACKET_SIZE, f"Tamanho invalido: {len(pkt)} != {PACKET_SIZE}"
    return pkt


def parse_packet(data):
    if len(data) != PACKET_SIZE:
        return None
    hdr = struct.unpack(HEADER_FMT, data[:32])
    if hdr[0] != NET_MAGIC or hdr[1] != NET_VERSION:
        return None
    p_car = unpack_car(data[56:152])
    car_id, skin_idx, meta_flags, _ = struct.unpack(CAR_META_FMT, data[152:160])
    name_raw = struct.unpack(NAME_FMT, data[160:184])[0].split(b"\x00", 1)[0]
    hit_seq, hit_atk, hit_tgt, _, hit_params = struct.unpack(HIT_FMT, data[184:244])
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
        "selected_car_id": car_id,
        "selected_skin_idx": skin_idx,
        "car_meta_flags": meta_flags,
        "player_name": name_raw.decode("cp1252", errors="ignore"),
        "weapon_hit": {
            "hit_seq": hit_seq,
            "attacker_slot": hit_atk,
            "target_slot": hit_tgt,
            "raw_params": hit_params,
        },
    }


def project_world_to_screen(world_pos, view_mat, proj_mat, vp_w, vp_h):
    x, y, z = world_pos
    vx = x * view_mat[0] + y * view_mat[4] + z * view_mat[8] + view_mat[12]
    vy = x * view_mat[1] + y * view_mat[5] + z * view_mat[9] + view_mat[13]
    vz = x * view_mat[2] + y * view_mat[6] + z * view_mat[10] + view_mat[14]
    vw = x * view_mat[3] + y * view_mat[7] + z * view_mat[11] + view_mat[15]

    cx = vx * proj_mat[0] + vy * proj_mat[4] + vz * proj_mat[8] + vw * proj_mat[12]
    cy = vx * proj_mat[1] + vy * proj_mat[5] + vz * proj_mat[9] + vw * proj_mat[13]
    cz = vx * proj_mat[2] + vy * proj_mat[6] + vz * proj_mat[10] + vw * proj_mat[14]
    cw = vx * proj_mat[3] + vy * proj_mat[7] + vz * proj_mat[11] + vw * proj_mat[15]

    if cw <= 0.1:
        return None
    ndc_x, ndc_y, ndc_z = cx / cw, cy / cw, cz / cw
    if ndc_z < 0.0 or ndc_z > 1.0 or abs(ndc_x) > 1.05 or abs(ndc_y) > 1.05:
        return None
    sx = (ndc_x * 0.5 + 0.5) * vp_w
    sy = (-ndc_y * 0.5 + 0.5) * vp_h
    return sx, sy


def run_self_test():
    assert struct.calcsize(HEADER_FMT) == 32
    assert struct.calcsize(ENDPOINT_FMT) == 8
    assert struct.calcsize(CAR_FMT) == 96
    assert struct.calcsize(CAR_META_FMT) == 8
    assert struct.calcsize(NAME_FMT) == 24
    assert struct.calcsize(HIT_FMT) == 60
    assert 32 + 24 + 96 + 8 + 24 + 60 == PACKET_SIZE

    s1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s3 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s1.bind(("127.0.0.1", 0))
        s2.bind(("127.0.0.1", 0))
        s3.bind(("127.0.0.1", 0))
        p1, p2, p3 = s1.getsockname()[1], s2.getsockname()[1], s3.getsockname()[1]

        track_p0 = (240.2, 1.1, 493.9)
        fake_hit = bytes((i * 3) & 0xFF for i in range(52))
        car2 = pack_car(pos=(245.5, 1.2, 725.0), real_speed=64.0, boosting=1, valid=1)
        pkt2 = build_packet(
            origin_slot=2,
            seq=10,
            race_phase=PHASE_WAITING_GRID,
            flags=PKT_FLAG_IN_RACE,
            race_instance_id=3,
            track_origin_p0=track_p0,
            player_car_bytes=car2,
            selected_car_id=2512,
            selected_skin_idx=2,
            car_meta_flags=CAR_META_VALID,
            player_name="OALCINO31415",
            hit_seq=42,
            hit_attacker=2,
            hit_target=1,
            hit_params=fake_hit,
        )
        s2.sendto(pkt2, ("127.0.0.1", p1))

        raw, _ = s1.recvfrom(2048)
        parsed = parse_packet(raw)
        assert parsed is not None
        assert parsed["origin_slot"] == 2
        assert parsed["race_phase"] == PHASE_WAITING_GRID
        assert parsed["selected_car_id"] == 2512
        assert parsed["selected_skin_idx"] == 2
        assert (parsed["car_meta_flags"] & CAR_META_VALID) != 0
        assert parsed["player_name"] == "OALCINO31415"
        assert parsed["weapon_hit"]["hit_seq"] == 42
        assert parsed["weapon_hit"]["attacker_slot"] == 2
        assert parsed["weapon_hit"]["target_slot"] == 1
        assert parsed["weapon_hit"]["raw_params"] == fake_hit

        # Deduplicacao de arma por hitSeq
        last_applied = [0, 0, 0]
        applied = []
        for _ in range(3):
            wh = parsed["weapon_hit"]
            atk_idx = wh["attacker_slot"] - 1
            if wh["hit_seq"] > last_applied[atk_idx]:
                last_applied[atk_idx] = wh["hit_seq"]
                applied.append(wh["hit_seq"])
        assert applied == [42], f"Deduplicacao falhou: {applied}"

        # Simula Relay do Host (Slot 1 -> Slot 3, offset 7 = flags)
        relayed = bytearray(raw)
        relayed[7] |= PKT_FLAG_RELAYED
        s1.sendto(bytes(relayed), ("127.0.0.1", p3))
        raw3, _ = s3.recvfrom(2048)
        parsed3 = parse_packet(raw3)
        assert parsed3 is not None
        assert (parsed3["flags"] & PKT_FLAG_RELAYED) != 0
        assert parsed3["player_name"] == "OALCINO31415"
        assert parsed3["selected_car_id"] == 2512

        # Versao antiga (v4) deve ser rejeitada
        old = bytearray(raw3)
        old[4] = 4
        assert parse_packet(bytes(old)) is None

        # Projecao 3D -> 2D Direct3D 9 (LH row-major)
        identity = [
            1, 0, 0, 0,
            0, 1, 0, 0,
            0, 0, 1, 0,
            0, 0, 0, 1,
        ]
        zn, zf = 1.0, 100.0
        fov_scale = 1.0  # fov=90 deg, square aspect simplified
        proj = [
            fov_scale, 0, 0, 0,
            0, fov_scale, 0, 0,
            0, 0, zf / (zf - zn), 1.0,
            0, 0, (-zn * zf) / (zf - zn), 0,
        ]
        center = project_world_to_screen((0.0, 0.0, 10.0), identity, proj, 1920.0, 1080.0)
        assert center is not None
        assert abs(center[0] - 960.0) < 0.5 and abs(center[1] - 540.0) < 0.5
        assert project_world_to_screen((0.0, 0.0, -5.0), identity, proj, 1920.0, 1080.0) is None
        assert project_world_to_screen((50.0, 0.0, 5.0), identity, proj, 1920.0, 1080.0) is None

        print("[OK] Self-test BeatThatNet v5 aprovado! (244 bytes, carro/pintura/nome, relay, armas PvP dedup, projecao 3D->2D OK)")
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
    print(f"[Sim 3P v5] Conectando Jogador 2 ('Amigo1') e Jogador 3 ('Amigo2') em {host_addr} a 100 Hz...")

    seq2, seq3 = 1, 1
    host_pkt = None
    t0 = time.monotonic()

    try:
        while (time.monotonic() - t0) < duration_sec:
            for s in (sock2, sock3):
                while True:
                    try:
                        data, _ = s.recvfrom(2048)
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

                c2 = pack_car(pos=pos2, quat=host_car["quat"], right=host_car["right"], up=host_car["up"], fwd=host_car["fwd"], lin_vel=host_car["lin_vel"], real_speed=host_car["real_speed"], valid=1)
                c3 = pack_car(pos=pos3, quat=host_car["quat"], right=host_car["right"], up=host_car["up"], fwd=host_car["fwd"], lin_vel=host_car["lin_vel"], real_speed=host_car["real_speed"], valid=1)
                p2 = build_packet(2, seq2, race_phase=phase, flags=PKT_FLAG_IN_RACE, track_origin_p0=track_p0, player_car_bytes=c2, selected_car_id=2505, selected_skin_idx=1, car_meta_flags=CAR_META_VALID, player_name="Amigo1")
                p3 = build_packet(3, seq3, race_phase=phase, flags=PKT_FLAG_IN_RACE, track_origin_p0=track_p0, player_car_bytes=c3, selected_car_id=2512, selected_skin_idx=2, car_meta_flags=CAR_META_VALID, player_name="Amigo2")
            else:
                p2 = build_packet(2, seq2, race_phase=PHASE_MENU_LOADING, selected_car_id=2505, selected_skin_idx=1, car_meta_flags=CAR_META_VALID, player_name="Amigo1")
                p3 = build_packet(3, seq3, race_phase=PHASE_MENU_LOADING, selected_car_id=2512, selected_skin_idx=2, car_meta_flags=CAR_META_VALID, player_name="Amigo2")

            seq2 += 1
            seq3 += 1
            sock2.sendto(p2, host_addr)
            sock3.sendto(p3, host_addr)
            time.sleep(0.01)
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
