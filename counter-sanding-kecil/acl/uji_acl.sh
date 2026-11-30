#!/usr/bin/env bash
# Menguji ACL terhadap broker yang SUDAH berjalan. Pakai broker uji/port lain dulu,
# jangan langsung ke broker produksi.
#   HOST=127.0.0.1 PORT=18883 PASS_LARAVEL=... PASS_SANDING=... PASS_BESAR=... PASS_HMI=... PASS_LAIN=... ./uji_acl.sh
# Butuh mosquitto_pub dan mosquitto_sub. PASS_BESAR = sandi pengguna "veneer" (mesin Sanding Besar) (mesin kedua).
# PASS_LAIN = sandi pengguna perangkat mesin lain ("lain").
set -u
HOST=${HOST:-127.0.0.1}; PORT=${PORT:-1883}
gagal=0; lulus=0

# diterima <pengguna_sub> <sandi_sub> <topik_sub> <pengguna_pub> <sandi_pub> <topik_pub>
# -> 0 bila pesan yang diterbitkan sampai ke pelanggan.
diterima() {
  local out; out=$(mktemp)
  mosquitto_sub -h "$HOST" -p "$PORT" -u "$1" -P "$2" -t "$3" -C 1 -W 3 >"$out" 2>/dev/null &
  local pid=$!
  sleep 0.6
  mosquitto_pub -h "$HOST" -p "$PORT" -u "$4" -P "$5" -t "$6" -m "uji-$$" 2>/dev/null
  wait $pid 2>/dev/null
  grep -q "uji-$$" "$out"; local r=$?; rm -f "$out"; return $r
}
harus_sampai() { if diterima "${@:2}"; then lulus=$((lulus+1)); echo "LULUS  $1"; else gagal=$((gagal+1)); echo "GAGAL  $1 (seharusnya SAMPAI)"; fi; }
harus_ditolak() { if diterima "${@:2}"; then gagal=$((gagal+1)); echo "GAGAL  $1 (seharusnya DITOLAK)"; else lulus=$((lulus+1)); echo "LULUS  $1"; fi; }

L=laravel; S=sanding; B=veneer; H=hmi_sanding; X=lain
harus_sampai  "laravel -> perintah OTA ke sanding"            $S $PASS_SANDING 'pabrik/sanding/ota_perintah' $L $PASS_LARAVEL 'pabrik/sanding/ota_perintah'
harus_ditolak "HMI tidak boleh memicu OTA"                    $S $PASS_SANDING 'pabrik/sanding/ota_perintah' $H $PASS_HMI     'pabrik/sanding/ota_perintah'
harus_ditolak "perangkat tidak boleh memicu OTA dirinya"      $L $PASS_LARAVEL 'pabrik/sanding/ota_perintah' $S $PASS_SANDING 'pabrik/sanding/ota_perintah'
harus_ditolak "perangkat lain tidak boleh memicu OTA sanding" $S $PASS_SANDING 'pabrik/sanding/ota_perintah' $X $PASS_LAIN    'pabrik/sanding/ota_perintah'
harus_sampai  "perangkat melapor ota_status ke laravel"       $L $PASS_LARAVEL 'pabrik/sanding/ota_status'   $S $PASS_SANDING 'pabrik/sanding/ota_status'
harus_ditolak "HMI tidak boleh memalsukan ota_status"         $L $PASS_LARAVEL 'pabrik/sanding/ota_status'   $H $PASS_HMI     'pabrik/sanding/ota_status'
harus_ditolak "perangkat lain tidak boleh memalsukan ota_status sanding" $L $PASS_LARAVEL 'pabrik/sanding/ota_status' $X $PASS_LAIN 'pabrik/sanding/ota_status'
for j in status ip jumlah jumlah2 mode ack versi; do
harus_sampai  "perangkat menulis $j"                          $L $PASS_LARAVEL "pabrik/sanding/$j"           $S $PASS_SANDING "pabrik/sanding/$j"
done
harus_ditolak "perangkat tidak boleh menulis topik mesin lain" $L $PASS_LARAVEL 'pabrik/lain/jumlah'         $S $PASS_SANDING 'pabrik/lain/jumlah'
harus_ditolak "perangkat tidak boleh menulis topik tak dikenal" $L $PASS_LARAVEL 'pabrik/sanding/aneh'       $S $PASS_SANDING 'pabrik/sanding/aneh'
harus_sampai  "HMI mengirim perintah ke sanding"              $S $PASS_SANDING 'pabrik/sanding/perintah'     $H $PASS_HMI     'pabrik/sanding/perintah'
harus_ditolak "perangkat tidak boleh mengirim perintah ke dirinya" $L $PASS_LARAVEL 'pabrik/sanding/perintah' $S $PASS_SANDING 'pabrik/sanding/perintah'
harus_ditolak "perangkat tidak boleh menyadap mesin lain"     $S $PASS_SANDING 'pabrik/lain/jumlah'          $X $PASS_LAIN    'pabrik/lain/jumlah'
harus_ditolak "perangkat tidak boleh menyadap pabrik/#"       $S $PASS_SANDING 'pabrik/#'                    $X $PASS_LAIN    'pabrik/lain/jumlah'
harus_sampai  "HMI menulis topiknya sendiri"                  $L $PASS_LARAVEL 'pabrik/hmi_sanding/diag'     $H $PASS_HMI     'pabrik/hmi_sanding/diag'
harus_ditolak "HMI tidak boleh menulis topik mesin lain"      $L $PASS_LARAVEL 'pabrik/lain/jumlah'          $H $PASS_HMI     'pabrik/lain/jumlah'

# ---- Dua mesin: tidak boleh saling mengganggu ----
harus_sampai  "laravel -> perintah OTA ke sanding-besar"      $B $PASS_BESAR 'pabrik/veneer/ota_perintah' $L $PASS_LARAVEL 'pabrik/veneer/ota_perintah'
harus_ditolak "sanding tidak boleh memicu OTA sanding-besar"  $B $PASS_BESAR 'pabrik/veneer/ota_perintah' $S $PASS_SANDING 'pabrik/veneer/ota_perintah'
harus_ditolak "sanding-besar tidak boleh memicu OTA sanding"  $S $PASS_SANDING 'pabrik/sanding/ota_perintah'     $B $PASS_BESAR   'pabrik/sanding/ota_perintah'
harus_ditolak "HMI sanding tidak boleh memicu OTA sanding-besar" $B $PASS_BESAR 'pabrik/veneer/ota_perintah' $H $PASS_HMI 'pabrik/veneer/ota_perintah'
harus_sampai  "sanding-besar melapor ota_status ke laravel"   $L $PASS_LARAVEL 'pabrik/veneer/ota_status' $B $PASS_BESAR   'pabrik/veneer/ota_status'
harus_ditolak "sanding tidak boleh memalsukan ota_status sanding-besar" $L $PASS_LARAVEL 'pabrik/veneer/ota_status' $S $PASS_SANDING 'pabrik/veneer/ota_status'
harus_ditolak "sanding-besar tidak boleh memalsukan ota_status sanding" $L $PASS_LARAVEL 'pabrik/sanding/ota_status' $B $PASS_BESAR 'pabrik/sanding/ota_status'
for j in status ip jumlah jumlah2 mode ack versi; do
harus_sampai  "sanding-besar menulis $j"                      $L $PASS_LARAVEL "pabrik/veneer/$j"     $B $PASS_BESAR   "pabrik/veneer/$j"
harus_ditolak "sanding tidak boleh menulis $j milik sanding-besar" $L $PASS_LARAVEL "pabrik/veneer/$j" $S $PASS_SANDING "pabrik/veneer/$j"
harus_ditolak "sanding-besar tidak boleh menulis $j milik sanding" $L $PASS_LARAVEL "pabrik/sanding/$j"     $B $PASS_BESAR   "pabrik/sanding/$j"
done
harus_ditolak "sanding tidak boleh menyadap sanding-besar"    $S $PASS_SANDING 'pabrik/veneer/ota_perintah' $L $PASS_LARAVEL 'pabrik/veneer/ota_perintah'
harus_ditolak "sanding-besar tidak boleh menyadap sanding"    $B $PASS_BESAR 'pabrik/sanding/ota_perintah'   $L $PASS_LARAVEL 'pabrik/sanding/ota_perintah'
harus_ditolak "sanding-besar tidak boleh menulis topik tak dikenal" $L $PASS_LARAVEL 'pabrik/veneer/aneh' $B $PASS_BESAR 'pabrik/veneer/aneh'

# tanpa login harus ditolak
out=$(mktemp)
mosquitto_sub -h "$HOST" -p "$PORT" -t 'pabrik/#' -C 1 -W 2 >"$out" 2>&1 &
pid=$!; sleep 0.5
mosquitto_pub -h "$HOST" -p "$PORT" -t 'pabrik/sanding/ota_perintah' -m anon-$$ 2>/dev/null
wait $pid 2>/dev/null
if grep -q "anon-$$" "$out"; then gagal=$((gagal+1)); echo "GAGAL  tanpa login seharusnya ditolak"; else lulus=$((lulus+1)); echo "LULUS  tanpa login ditolak"; fi
rm -f "$out"

echo; echo "$lulus lulus, $gagal gagal"
[ "$gagal" -eq 0 ]
