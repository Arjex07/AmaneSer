#!/usr/bin/env python3
import struct
import os

def parse_nvs(filepath):
    if not os.path.exists(filepath):
        return {}, [], [], {}
    with open(filepath, 'rb') as f:
        data = f.read()

    namespaces = {}
    entries = []

    for page_offset in range(0, len(data), 4096):
        page = data[page_offset:page_offset+4096]
        for entry_offset in range(64, 4096, 32):
            entry = page[entry_offset:entry_offset+32]
            if len(entry) < 32 or entry == b'\xff'*32:
                continue
            ns, ptype = entry[0], entry[1]
            key = entry[8:24].split(b'\x00')[0].decode('ascii', errors='ignore')
            val_data = entry[24:32]
            if ns == 0 and ptype == 0x01:
                namespaces[val_data[0]] = key
            else:
                entries.append((ns, key, ptype, val_data))

    min_pts = []
    latest_vals = {}
    for ns, key, ptype, val_data in entries:
        ns_name = namespaces.get(ns, str(ns))
        if ns_name == 'amaneser':
            if ptype == 0x02:
                val = struct.unpack('<H', val_data[:2])[0]
                if key == 'min_per_pt':
                    min_pts.append(val)
                latest_vals[key] = val
            elif ptype == 0x01:
                val = val_data[0]
                latest_vals[key] = val
            elif ptype == 0x04:
                val = struct.unpack('<I', val_data[:4])[0]
                latest_vals[key] = val
            elif ptype == 0x08:
                val = struct.unpack('<Q', val_data[:8])[0]
                latest_vals[key] = val
            else:
                latest_vals[key] = val_data.hex()
    return namespaces, entries, min_pts, latest_vals

def main():
    ns_old, e_old, min_pts_old, latest_old = parse_nvs('/tmp/nvs_now.bin')
    ns_new, e_new, min_pts_new, latest_new = parse_nvs('/tmp/nvs_oct27.bin')

    print(f'Muestras anteriores (Lunes 26): {len(min_pts_old)}')
    print(f'Muestras actuales (Martes 27): {len(min_pts_new)}')
    new_count = len(min_pts_new) - len(min_pts_old)
    print(f'Nuevas muestras de descarga registradas: {new_count}')
    if new_count > 0:
        new_samples = min_pts_new[len(min_pts_old):]
        print(f'Nuevos valores registrados (minutos por cada 1%): {new_samples}')
        avg_recent = sum(new_samples) / len(new_samples)
        print(f'Promedio de descarga reciente: {avg_recent:.2f} min por 1%')
        est_hours = (avg_recent * 100) / 60
        print(f'Autonomia real proyectada: {est_hours:.2f} horas')
        current_ma = 450.0 / est_hours
        print(f'Consumo promedio medido: {current_ma:.1f} mA')
    else:
        print('Total muestras min_per_pt:', len(min_pts_new))
        print('Ultimas 20 muestras totales:', min_pts_new[-20:])
        if min_pts_new:
            avg_recent = sum(min_pts_new[-20:]) / len(min_pts_new[-20:])
            print(f'Promedio de ultimas 20 muestras: {avg_recent:.2f} min/pt ({avg_recent * 100 / 60:.2f} h)')

    print('\nValores actuales en namespace "amaneser":', latest_new)

if __name__ == '__main__':
    main()
