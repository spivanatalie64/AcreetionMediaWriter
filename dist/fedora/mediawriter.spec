Name:           mediawriter
Version:        5.0.0
Release:        1%{?dist}
Summary:        AcreetionOS Media Writer

URL:            https://github.com/spivanatalie64/AcreetionMediaWriter
Source0:        https://github.com/spivanatalie64/AcreetionMediaWriter/archive/MediaWriter-%{version}.tar.gz

Provides:       liveusb-creator = %{version}-%{release}
Obsoletes:      liveusb-creator <= 3.95.4-2

BuildRequires:  gcc-c++
BuildRequires:  gettext
BuildRequires:  python3
BuildRequires:  cmake
BuildRequires:  make
BuildRequires:  libappstream-glib
BuildRequires:  pkgconf-pkg-config
BuildRequires:  gtk3-devel
BuildRequires:  libsoup3-devel
BuildRequires:  json-glib-devel
BuildRequires:  xz-devel

Requires:       gtk3
Requires:       libsoup3
Requires:       json-glib

%if !0%{?flatpak}
Requires:       polkit
%endif
Requires:       xz-libs

%if !0%{?flatpak}
%if 0%{?fedora} && 0%{?fedora} != 25
Requires: storaged
%else
Requires: udisks
%endif
%endif

%description
A tool to write images of AcreetionOS media to portable drives
like flash drives or memory cards.

%prep
%autosetup -p1 -n MediaWriter-%{version}

%build
%cmake

%cmake_build

%install
%cmake_install

%check
appstream-util validate-relax --nonet %{buildroot}/%{_datadir}/metainfo/org.acreetionos.MediaWriter.metainfo.xml

%files
%{_bindir}/%{name}
%{_libexecdir}/%{name}/
%{_datadir}/metainfo/org.acreetionos.MediaWriter.metainfo.xml
%{_datadir}/applications/org.acreetionos.MediaWriter.desktop
%{_datadir}/icons/hicolor/16x16/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/22x22/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/24x24/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/32x32/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/48x48/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/64x64/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/128x128/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/256x256/apps/org.acreetionos.MediaWriter.png
%{_datadir}/icons/hicolor/512x512/apps/org.acreetionos.MediaWriter.png

%changelog
* Mon May 09 06 2022 Jan Grulich <jgrulich@redhat.com> - 5.0.0-1
- 5.0.0
