#!/bin/sh
# An update end to end without the internet: build/test_appupdate against tools/app/fake_github.py
set -eu
T=build/appupdate
P=${PORT:-8790}
rm -rf $T
mkdir -p $T/rel/App/a/b/c $T/rel/App/rec $T/bad $T/old/rec $T/nocert
fail() { echo "appupdate: $*" >&2; exit 1; }

echo new > $T/rel/App/app
echo new > $T/rel/App/launch.sh
echo new > $T/rel/App/a/b/c/four.txt
seq 1 20000 > $T/rel/App/README.md
for f in state.txt rec/1.wav stations.txt first.txt; do echo theirs > $T/rel/App/$f; done
(cd $T/rel && python3 -c '
import zipfile, os
z = zipfile.ZipFile("App.muxapp", "w", zipfile.ZIP_DEFLATED)
for d, _, fs in os.walk("App"):
    for f in sorted(fs): z.write(os.path.join(d, f))
z.writestr("App/../out.txt", "no")
z.writestr("App/x/../../out.txt", "no")
z.writestr("elsewhere.txt", "no")')
echo old > $T/old/app
for f in state.txt rec/1.wav stations.txt; do echo mine > $T/old/$f; done
cp $T/rel/App/README.md $T/old/
touch -t 200101010000 $T/old/README.md
cp -r $T/old $T/before
head -c 3000 $T/rel/App.muxapp > $T/bad/App.muxapp

# (into a folder without the README: a file that is the same already isn't unpacked, so damage to it doesn't matter)
cp -r $T/old $T/dmg && rm $T/dmg/README.md && cp -r $T/dmg $T/dmg0
build/test_appupdate --cut
build/test_appupdate --damage $T/rel/App.muxapp $T/dmg $T/dmg0

openssl req -x509 -newkey rsa:2048 -nodes -keyout $T/key.pem -out $T/cert.pem -days 2 -subj /CN=127.0.0.1 \
	-addext subjectAltName=IP:127.0.0.1,DNS:localhost 2>/dev/null
openssl req -x509 -newkey rsa:2048 -nodes -keyout $T/key2.pem -out $T/other.pem -days 2 -subj /CN=other 2>/dev/null
F=tools/app/fake_github.py
python3 $F $T/rel --asset App.muxapp --port $P & a=$!
python3 $F $T/bad --asset App.muxapp --port $((P + 1)) & b=$!
python3 $F $T/rel --asset App.muxapp --port $((P + 2)) --tls $T/cert.pem $T/key.pem & c=$!
trap 'kill $a $b $c 2>/dev/null || true' EXIT
for p in http://127.0.0.1:$P http://127.0.0.1:$((P + 1)) https://127.0.0.1:$((P + 2)); do
	for i in $(seq 1 50); do curl -sk --noproxy '*' -o /dev/null $p/latest.json && break; sleep 0.1; done
done
up() { APP_UPDATE_API=$1/latest.json build/test_appupdate "$2" 2>&1; }

out=$(up https://localhost:$((P + 2)) $T/nocert) && fail "HTTPS opened without certificates"
echo "$out" | grep -q "no CA certificates" || fail "without certificates: $out"
mkdir -p $T/wrong && cp $T/other.pem $T/wrong/cacert.pem
out=$(up https://localhost:$((P + 2)) $T/wrong) && fail "a server it can't trust was believed"
echo "$out" | grep -q "not trusted" || fail "an unknown certificate: $out"
build/test_appupdate --get https://localhost:$((P + 2))/latest.json strict 2>/dev/null && fail "strict: HTTPS without certificates"
build/test_appupdate --get https://localhost:$((P + 2))/latest.json lenient > /dev/null 2>&1 || fail "lenient: no HTTPS without certificates"
build/test_appupdate --get http://localhost:$P/latest.json strict > /dev/null || fail "a kept connection"
echo "appupdate: only a server it can check is believed"

up http://127.0.0.1:$((P + 1)) $T/old > /dev/null && fail "half a package was installed"
diff -r $T/before $T/old > /dev/null || fail "a failed update changed the folder"

cp $T/cert.pem $T/old/cacert.pem
up https://localhost:$((P + 2)) $T/old > $T/out.txt || fail "$(cat $T/out.txt)"
test "$(cat $T/old/app)" = new && test -x $T/old/app && test -x $T/old/launch.sh || fail "the program"
test "$(cat $T/old/a/b/c/four.txt)" = new || fail "folders"
for f in state.txt rec/1.wav stations.txt; do test "$(cat $T/old/$f)" = mine || fail "the player's $f was replaced"; done
test "$(cat $T/old/first.txt)" = theirs || fail "a new file"
test "$(date -r $T/old/README.md +%Y)" = 2001 || fail "a file already the same was written"
test -z "$(find $T -name '*.new' -o -name out.txt -path '*old*' -o -name elsewhere.txt)" || fail "files left behind"
echo "appupdate: ok"
