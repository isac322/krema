# Krema test build with icon shadows (Gentoo)
Installs the normal `krema` (0.15.0 plus the icon shadows) in `/usr`, in place of the one you have. Your settings stay; to be safe, copy them first: `cp ~/.config/kremarc ~/kremarc.bak`

**1. If you installed Krema by hand** (`cmake --install`), remove that copy first, as root in its build directory. Portage only warns and overwrites a copy in `/usr`, and a copy in `/usr/local` or `~/.local` would hide the new one. If you use an ebuild of your own in another category, unmerge it instead.
```
xargs -d '\n' rm -f < install_manifest.txt
```
**2. Install, as root.** If `package.accept_keywords` is a file on your system, add the `echo` line's text to that file.
```
mkdir -p /var/db/repos /etc/portage/repos.conf /etc/portage/package.accept_keywords
curl -fL https://raw.githubusercontent.com/isac322/krema/ci-media/pr-icon-layers/krema-gentoo-overlay.tar.gz | tar -xz -C /var/db/repos
printf '[krema-test]\nlocation = /var/db/repos/krema-test\nauto-sync = no\n' > /etc/portage/repos.conf/krema-test.conf
echo 'kde-misc/krema::krema-test' > /etc/portage/package.accept_keywords/krema-test
emerge -v kde-misc/krema::krema-test
```
If Portage reports a digest mismatch, GitHub has repacked the source archive: run `rm /var/db/repos/krema-test/kde-misc/krema/Manifest; ebuild /var/db/repos/krema-test/kde-misc/krema/krema-*.ebuild manifest`, then `emerge` again.
**3. Restart Krema, as your user** (or log out and in): `pkill -x krema; sleep 1; (setsid /usr/bin/krema >/dev/null 2>&1 &)`

**4. Try it.** Settings > Light & Shadow: turn the light on (it is off by default). In the picture, the left handle lifts the icons, the right one the panel. For icons without a panel: Look > Transparent.

**Go back**, as root; then install your own Krema again (`cmake --install .` in its build directory, or `emerge` your ebuild) and repeat step 3:
```
emerge --unmerge kde-misc/krema
rm -r /var/db/repos/krema-test /etc/portage/repos.conf/krema-test.conf /etc/portage/package.accept_keywords/krema-test
```
