
  var Module = typeof Module !== 'undefined' ? Module : {};

  if (!Module['expectedDataFileDownloads']) Module['expectedDataFileDownloads'] = 0;
  Module['expectedDataFileDownloads']++;
  (() => {
    // Do not attempt to redownload the virtual filesystem data when in a pthread or a Wasm Worker context.
    var isPthread = typeof ENVIRONMENT_IS_PTHREAD !== 'undefined' && ENVIRONMENT_IS_PTHREAD;
    var isWasmWorker = typeof ENVIRONMENT_IS_WASM_WORKER !== 'undefined' && ENVIRONMENT_IS_WASM_WORKER;
    if (isPthread || isWasmWorker) return;
    var isNode = globalThis.process && globalThis.process.versions && globalThis.process.versions.node && globalThis.process.type != 'renderer';
    async function loadPackage(metadata) {

      var PACKAGE_PATH = '';
      if (typeof window === 'object') {
        PACKAGE_PATH = window['encodeURIComponent'](window.location.pathname.substring(0, window.location.pathname.lastIndexOf('/')) + '/');
      } else if (typeof process === 'undefined' && typeof location !== 'undefined') {
        // web worker
        PACKAGE_PATH = encodeURIComponent(location.pathname.substring(0, location.pathname.lastIndexOf('/')) + '/');
      }
      var PACKAGE_NAME = 'rockboxui.data';
      var REMOTE_PACKAGE_BASE = 'rockboxui.data';
      var REMOTE_PACKAGE_NAME = Module['locateFile'] ? Module['locateFile'](REMOTE_PACKAGE_BASE, '') : REMOTE_PACKAGE_BASE;
      var REMOTE_PACKAGE_SIZE = metadata['remote_package_size'];

      async function fetchRemotePackage(packageName, packageSize) {
        if (isNode) {
          var contents = require('fs').readFileSync(packageName);
          return new Uint8Array(contents).buffer;
        }
        if (!Module['dataFileDownloads']) Module['dataFileDownloads'] = {};
        try {
          var response = await fetch(packageName);
        } catch (e) {
          throw new Error(`Network Error: ${packageName}`, {e});
        }
        if (!response.ok) {
          throw new Error(`${response.status}: ${response.url}`);
        }

        const chunks = [];
        const headers = response.headers;
        const total = Number(headers.get('Content-Length') || packageSize);
        let loaded = 0;

        Module['setStatus'] && Module['setStatus']('Downloading data...');
        const reader = response.body.getReader();

        while (1) {
          var {done, value} = await reader.read();
          if (done) break;
          chunks.push(value);
          loaded += value.length;
          Module['dataFileDownloads'][packageName] = {loaded, total};

          let totalLoaded = 0;
          let totalSize = 0;

          for (const download of Object.values(Module['dataFileDownloads'])) {
            totalLoaded += download.loaded;
            totalSize += download.total;
          }

          Module['setStatus'] && Module['setStatus'](`Downloading data... (${totalLoaded}/${totalSize})`);
        }

        const packageData = new Uint8Array(chunks.map((c) => c.length).reduce((a, b) => a + b, 0));
        let offset = 0;
        for (const chunk of chunks) {
          packageData.set(chunk, offset);
          offset += chunk.length;
        }
        return packageData.buffer;
      }

      var fetchPromise;
      var fetched = Module['getPreloadedPackage'] && Module['getPreloadedPackage'](REMOTE_PACKAGE_NAME, REMOTE_PACKAGE_SIZE);

      if (!fetched) {
        // Note that we don't use await here because we want to execute the
        // the rest of this function immediately.
        fetchPromise = fetchRemotePackage(REMOTE_PACKAGE_NAME, REMOTE_PACKAGE_SIZE);
      }

    async function runWithFS(Module) {

      function assert(check, msg) {
        if (!check) throw new Error(msg);
      }
Module['FS_createPath']("/", "simdisk", true, true);
Module['FS_createPath']("/simdisk", ".rockbox", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "codepages", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "docs", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "icons", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "langs", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "themes", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "wps", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "iclassic_square", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "iclassic_square_dark", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "iclassic_square_light", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "scrim", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "scrim_p", true, true);

      async function processPackageData(arrayBuffer) {
        assert(arrayBuffer, 'Loading data file failed.');
        assert(arrayBuffer.constructor.name === ArrayBuffer.name, 'bad input to processPackageData ' + arrayBuffer.constructor.name);
        var byteArray = new Uint8Array(arrayBuffer);
        var curr;
        // Reuse the bytearray from the XHR as the source for file reads.
          for (var file of metadata['files']) {
            var name = file['filename'];
            var data = byteArray.subarray(file['start'], file['end']);
            // canOwn this data in the filesystem, it is a slice into the heap that will never change
        Module['FS_createDataFile'](name, null, data, true, true, true);
          }
          Module['removeRunDependency']('datafile_rockboxui.data');
      }
      Module['addRunDependency']('datafile_rockboxui.data');

      if (!Module['preloadResults']) Module['preloadResults'] = {};

      Module['preloadResults'][PACKAGE_NAME] = {fromCache: false};
      if (!fetched) {
        fetched = await fetchPromise;
      }
      await processPackageData(fetched);

    }
    // Detect whether the module JS file has already been loaded.
    if (Module['FS_createPath']) {
      runWithFS(Module);
    } else {
      if (!Module['preRun']) Module['preRun'] = [];
      Module['preRun'].push(runWithFS); // FS is not initialized yet, wait for it
    }

    }
    loadPackage({"files": [{"filename": "/simdisk/.rockbox/bookmark.ignore", "start": 0, "end": 0}, {"filename": "/simdisk/.rockbox/codepages/932.cp", "start": 0, "end": 65536}, {"filename": "/simdisk/.rockbox/codepages/936.cp", "start": 65536, "end": 131072}, {"filename": "/simdisk/.rockbox/codepages/949.cp", "start": 131072, "end": 196608}, {"filename": "/simdisk/.rockbox/codepages/950.cp", "start": 196608, "end": 262144}, {"filename": "/simdisk/.rockbox/codepages/iso.cp", "start": 262144, "end": 264448}, {"filename": "/simdisk/.rockbox/database.ignore", "start": 264448, "end": 264448}, {"filename": "/simdisk/.rockbox/default-config.cfg", "start": 264448, "end": 265331}, {"filename": "/simdisk/.rockbox/docs/COPYING.txt", "start": 265331, "end": 280458}, {"filename": "/simdisk/.rockbox/docs/LICENSES.txt", "start": 280458, "end": 314356}, {"filename": "/simdisk/.rockbox/docs/sample.colours", "start": 314356, "end": 314438}, {"filename": "/simdisk/.rockbox/docs/sample.icons", "start": 314438, "end": 314667}, {"filename": "/simdisk/.rockbox/docs/settings-help.txt", "start": 314667, "end": 424028}, {"filename": "/simdisk/.rockbox/icons/line_in.png", "start": 424028, "end": 427644}, {"filename": "/simdisk/.rockbox/icons/tango_icons.16x16.bmp", "start": 427644, "end": 460534}, {"filename": "/simdisk/.rockbox/icons/tango_icons_viewers.16x16.bmp", "start": 460534, "end": 471920}, {"filename": "/simdisk/.rockbox/icons/viewers.6x8x16.bmp", "start": 471920, "end": 474054}, {"filename": "/simdisk/.rockbox/langs/InvalidVoice_english.talk", "start": 474054, "end": 478170}, {"filename": "/simdisk/.rockbox/langs/arabic.lng", "start": 478170, "end": 512477}, {"filename": "/simdisk/.rockbox/langs/basque.lng", "start": 512477, "end": 545104}, {"filename": "/simdisk/.rockbox/langs/bulgarian.lng", "start": 545104, "end": 592851}, {"filename": "/simdisk/.rockbox/langs/catala.lng", "start": 592851, "end": 626329}, {"filename": "/simdisk/.rockbox/langs/chinese-simp.lng", "start": 626329, "end": 658655}, {"filename": "/simdisk/.rockbox/langs/chinese-trad.lng", "start": 658655, "end": 691002}, {"filename": "/simdisk/.rockbox/langs/czech.lng", "start": 691002, "end": 725242}, {"filename": "/simdisk/.rockbox/langs/dansk.lng", "start": 725242, "end": 757545}, {"filename": "/simdisk/.rockbox/langs/deutsch.lng", "start": 757545, "end": 794471}, {"filename": "/simdisk/.rockbox/langs/eesti.lng", "start": 794471, "end": 826538}, {"filename": "/simdisk/.rockbox/langs/english-us.lng", "start": 826538, "end": 857884}, {"filename": "/simdisk/.rockbox/langs/english.lng", "start": 857884, "end": 889268}, {"filename": "/simdisk/.rockbox/langs/espanol.lng", "start": 889268, "end": 928777}, {"filename": "/simdisk/.rockbox/langs/esperanto.lng", "start": 928777, "end": 960885}, {"filename": "/simdisk/.rockbox/langs/finnish.lng", "start": 960885, "end": 993972}, {"filename": "/simdisk/.rockbox/langs/francais.lng", "start": 993972, "end": 1034048}, {"filename": "/simdisk/.rockbox/langs/galego.lng", "start": 1034048, "end": 1067588}, {"filename": "/simdisk/.rockbox/langs/greek.lng", "start": 1067588, "end": 1111946}, {"filename": "/simdisk/.rockbox/langs/hebrew.lng", "start": 1111946, "end": 1147421}, {"filename": "/simdisk/.rockbox/langs/hindi.lng", "start": 1147421, "end": 1182046}, {"filename": "/simdisk/.rockbox/langs/hrvatski.lng", "start": 1182046, "end": 1215661}, {"filename": "/simdisk/.rockbox/langs/islenska.lng", "start": 1215661, "end": 1247613}, {"filename": "/simdisk/.rockbox/langs/italiano.lng", "start": 1247613, "end": 1284427}, {"filename": "/simdisk/.rockbox/langs/japanese.lng", "start": 1284427, "end": 1330336}, {"filename": "/simdisk/.rockbox/langs/korean.lng", "start": 1330336, "end": 1364964}, {"filename": "/simdisk/.rockbox/langs/latviesu.lng", "start": 1364964, "end": 1401017}, {"filename": "/simdisk/.rockbox/langs/lietuviu.lng", "start": 1401017, "end": 1434225}, {"filename": "/simdisk/.rockbox/langs/magyar.lng", "start": 1434225, "end": 1470540}, {"filename": "/simdisk/.rockbox/langs/moldoveneste.lng", "start": 1470540, "end": 1505155}, {"filename": "/simdisk/.rockbox/langs/nederlands.lng", "start": 1505155, "end": 1541271}, {"filename": "/simdisk/.rockbox/langs/norsk-nynorsk.lng", "start": 1541271, "end": 1573347}, {"filename": "/simdisk/.rockbox/langs/norsk.lng", "start": 1573347, "end": 1605672}, {"filename": "/simdisk/.rockbox/langs/polski.lng", "start": 1605672, "end": 1644259}, {"filename": "/simdisk/.rockbox/langs/portugues-brasileiro.lng", "start": 1644259, "end": 1682128}, {"filename": "/simdisk/.rockbox/langs/portugues.lng", "start": 1682128, "end": 1715707}, {"filename": "/simdisk/.rockbox/langs/romaneste.lng", "start": 1715707, "end": 1750321}, {"filename": "/simdisk/.rockbox/langs/russian.lng", "start": 1750321, "end": 1796685}, {"filename": "/simdisk/.rockbox/langs/slovak.lng", "start": 1796685, "end": 1831654}, {"filename": "/simdisk/.rockbox/langs/slovenscina.lng", "start": 1831654, "end": 1863721}, {"filename": "/simdisk/.rockbox/langs/srpski.lng", "start": 1863721, "end": 1908583}, {"filename": "/simdisk/.rockbox/langs/svenska.lng", "start": 1908583, "end": 1942770}, {"filename": "/simdisk/.rockbox/langs/tagalog.lng", "start": 1942770, "end": 1975001}, {"filename": "/simdisk/.rockbox/langs/thai.lng", "start": 1975001, "end": 2018617}, {"filename": "/simdisk/.rockbox/langs/turkce.lng", "start": 2018617, "end": 2053415}, {"filename": "/simdisk/.rockbox/langs/ukrainian.lng", "start": 2053415, "end": 2099525}, {"filename": "/simdisk/.rockbox/langs/vietnamese.lng", "start": 2099525, "end": 2136973}, {"filename": "/simdisk/.rockbox/langs/vlaams.lng", "start": 2136973, "end": 2170141}, {"filename": "/simdisk/.rockbox/langs/voicestrings.zip", "start": 2170141, "end": 2982823}, {"filename": "/simdisk/.rockbox/langs/walon.lng", "start": 2982823, "end": 3016465}, {"filename": "/simdisk/.rockbox/rockbox-info.txt", "start": 3016465, "end": 3017478}, {"filename": "/simdisk/.rockbox/tagnavi.config", "start": 3017478, "end": 3026387}, {"filename": "/simdisk/.rockbox/talkclips.ignore", "start": 3026387, "end": 3026387}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.cfg", "start": 3026387, "end": 3027374}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.options", "start": 3027374, "end": 3033610}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.preferences", "start": 3033610, "end": 3036434}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.cfg", "start": 3036434, "end": 3037948}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.options", "start": 3037948, "end": 3045319}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.preferences", "start": 3045319, "end": 3049078}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.cfg", "start": 3049078, "end": 3050597}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.options", "start": 3050597, "end": 3057970}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.preferences", "start": 3057970, "end": 3061730}, {"filename": "/simdisk/.rockbox/themes/rockbox_default_icons.cfg", "start": 3061730, "end": 3061872}, {"filename": "/simdisk/.rockbox/themes/rockbox_failsafe.cfg", "start": 3061872, "end": 3062248}, {"filename": "/simdisk/.rockbox/themes/scrim.cfg", "start": 3062248, "end": 3062924}, {"filename": "/simdisk/.rockbox/themes/scrim.options", "start": 3062924, "end": 3064770}, {"filename": "/simdisk/.rockbox/themes/scrim.preferences", "start": 3064770, "end": 3066441}, {"filename": "/simdisk/.rockbox/themes/scrim_p.cfg", "start": 3066441, "end": 3067123}, {"filename": "/simdisk/.rockbox/trim.config", "start": 3067123, "end": 3069190}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.fms", "start": 3069190, "end": 3076043}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.sbs", "start": 3076043, "end": 3115415}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.wps", "start": 3115415, "end": 3131257}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery.bmp", "start": 3131257, "end": 3140111}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging.bmp", "start": 3140111, "end": 3148965}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging_dark.bmp", "start": 3148965, "end": 3157819}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_dark.bmp", "start": 3157819, "end": 3166673}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_light.bmp", "start": 3166673, "end": 3166767}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_needle.bmp", "start": 3166767, "end": 3166921}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover.bmp", "start": 3166921, "end": 3247231}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover_turned.bmp", "start": 3247231, "end": 3347749}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/repeat.bmp", "start": 3347749, "end": 3353883}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/scrubber.bmp", "start": 3353883, "end": 3353997}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/shuffle.bmp", "start": 3353997, "end": 3355571}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.fms", "start": 3355571, "end": 3363915}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.sbs", "start": 3363915, "end": 3406912}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.wps", "start": 3406912, "end": 3425475}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery.bmp", "start": 3425475, "end": 3434329}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery_charging.bmp", "start": 3434329, "end": 3443183}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_light.bmp", "start": 3443183, "end": 3443277}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_needle.bmp", "start": 3443277, "end": 3443431}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover.bmp", "start": 3443431, "end": 3523741}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover_turned.bmp", "start": 3523741, "end": 3624259}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/repeat.bmp", "start": 3624259, "end": 3630393}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/scrubber.bmp", "start": 3630393, "end": 3630507}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/shuffle.bmp", "start": 3630507, "end": 3632081}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.fms", "start": 3632081, "end": 3640450}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.sbs", "start": 3640450, "end": 3683539}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.wps", "start": 3683539, "end": 3702229}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery.bmp", "start": 3702229, "end": 3711083}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery_charging.bmp", "start": 3711083, "end": 3719937}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_light.bmp", "start": 3719937, "end": 3720031}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_needle.bmp", "start": 3720031, "end": 3720185}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover.bmp", "start": 3720185, "end": 3800495}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover_turned.bmp", "start": 3800495, "end": 3901013}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/repeat.bmp", "start": 3901013, "end": 3907147}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/scrubber.bmp", "start": 3907147, "end": 3907261}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/shuffle.bmp", "start": 3907261, "end": 3908835}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.fms", "start": 3908835, "end": 3908967}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.sbs", "start": 3908967, "end": 3909099}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wps", "start": 3909099, "end": 3909231}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wrs", "start": 3909231, "end": 3909363}, {"filename": "/simdisk/.rockbox/wps/scrim.fms", "start": 3909363, "end": 3923127}, {"filename": "/simdisk/.rockbox/wps/scrim.sbs", "start": 3923127, "end": 3946580}, {"filename": "/simdisk/.rockbox/wps/scrim.wps", "start": 3946580, "end": 3950325}, {"filename": "/simdisk/.rockbox/wps/scrim/dial_needle.bmp", "start": 3950325, "end": 3950651}, {"filename": "/simdisk/.rockbox/wps/scrim/volband.bmp", "start": 3950651, "end": 3955025}, {"filename": "/simdisk/.rockbox/wps/scrim/volfill.bmp", "start": 3955025, "end": 3959399}, {"filename": "/simdisk/.rockbox/wps/scrim_p.fms", "start": 3959399, "end": 3973165}, {"filename": "/simdisk/.rockbox/wps/scrim_p.wps", "start": 3973165, "end": 3975959}, {"filename": "/simdisk/.rockbox/wps/scrim_p/dial_needle.bmp", "start": 3975959, "end": 3976285}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volband.bmp", "start": 3976285, "end": 3980659}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volfill.bmp", "start": 3980659, "end": 3985033}], "remote_package_size": 3985033});

  })();
