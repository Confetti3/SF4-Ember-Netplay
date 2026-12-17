// needs: nothing
// What every page with scripts shares: the release data that is edited at
// each release, and the small helpers the pages would otherwise each carry.
// Every such page loads this first (scripts/site/shell.py; all deferred, so in
// order) and reads window.EmberSite.
(function () {
  'use strict';

  // The Stable release a tournament match asks for. Both fighters need the
  // same build, so a match page names this one; bump it with each release,
  // as VERSIONS below names each room build.
  var STABLE_VERSION = '1.7.4';

  // Sidecar build IDs of the releases public rooms run, newest first. Add the
  // new one at the top at each release: the rooms page lists the first one's
  // rooms first and without a version chip. A room on a build not listed here
  // says "Other version".
  var VERSIONS = [
    ['c3e80ab349cba523b48a627c98a67a3994540a6682851df00263854d7d6b1a3b', '1.7.4'],
    ['b867d3d8d7675cd0d18d5d8b0a153241b3cefeef2285e628d28d4eff200d89e8', '1.7.3'],
    ['bb52314e298f14e802896c6c067f5a9420d065b0a0fcd14e740ca4b73320dc9e', '1.7.2'],
    ['0271ecdc9f645466c4d54d5b7790fde0b946378a972bfb8fbbdd18eaf3ef2027', '1.7.1'],
    ['29a6320be01fdd5dd8debc1af41794ca95694e9018f791e5910967d7e7b5c836', '1.7.0'],
    ['c6ca5be0fe6dd798b981899711b505b88f8f453cdab7863ce89665243e851e5c', '1.6.5'],
    ['300e48bfd75cff8df58e6d28e5696091bb825f692f3e257539a02b478fc296a2', '1.6.4'],
    ['a0fa48fc5383259e64a551c010ac18e8df29e46b0d26f7d14a71e0cf90bbfdd4', '1.6.3'],
    ['aa96bd368d3a5f337f0eb586654fedae45f6c81f4f5e38e1ca47c2249e7826d0', '1.6.2'],
    ['0a171224a4e8901053806b5a7b3c7b84ca77d84b2a1180701bc45788d2ec8a27', '1.6.1'],
    ['eb71574f17a77a3dda6b2843c55c5a900fff0bf62ba56bfa0bfbb2f6c9563882', '1.6.0'],
    ['169d1b773063972130a56eb53813dbdd1541defddd3e2ea09363582e92f6bfc8', '1.5.7'],
    ['3b60e19175b5973b43bad2e947b9ecb274ac56e8dd85398e106cc880a5e4fe0e', '1.5.6'],
    ['5f59a0bfa27b8b3ea53fa3df005cee64decdbf3c2f72bc686e56db2639b74136', '1.5.5'],
    ['ee8286f2e4373b41c097081e11ae39519e00daa3d1c375f46349f33127c7a366', '1.5.4'],
    ['9bb61c78972f2499968b4c0315d192ccb0210cecae183aa39348ec6d1b171796', '1.5.3'],
    ['9d54b9caacc70326953e7ea164e8d3c0fd488eeede2252c1c5cf2e4a05ea526a', '1.5.2'],
    ['89c09ab3732be210c22479b0e53a92012b476974e138cfde31ab9b1c63724ea5', '1.5.1'],
    ['4801144adc6059233593e1e445f30971a76b86dfeabc804662ab4a81668e17b6', '1.5.0'],
    ['5161a3978f7cba2aabf1270f6a88143a6e5f87d8bd808010a60108a4fa7a1469', '1.4.1'],
    ['ed1933800aa0099c4ebd435db3e2d6d174666121079301913df3ffa239de3c8d', '1.4.0'],
    ['fa57472adffd80ed65c943577b4cba204a5673640a167d5c94b83f89bb4fbd77', '1.3.1'],
    ['1668cadbd970fd75b019ff6c1f4f56eb6f0712c16013b3e5c50f29aac32c0b38', '1.3.0'],
    ['77b8c778dc1a4dc81ef0de4dbff808057534e920706eb65977a1d39f6eb2bd63', '1.3.0 Nightly'],
    ['900d86d6dc991a71378dd626bbe0ad1c77d1006215745cca406f96e684d4546d', '1.3.0 Nightly'],
    ['484be955acd1cbd11350b4672191306048fd32984f8c71ffc1b3953808da4884', '1.2.0'],
    ['1b21c6a92db3e9009edfa0fe9643b67db05fc430c86819363908284b5e7502da', '1.2.0 Nightly'],
    ['400f36a4a4353c86e8f2c294b4490f287895f9849137daa284ce822e1596b2cd', '1.1.2'],
    ['3581000c7b42636e90b6c14dc378cad67c621f8bc82ae6f0900476323c5723d0', '1.1.1'],
    ['d3dafb0b0a96f8a0152ac6edf76d79272ed085e618cc4dcc656018a918f56166', '1.1.0'],
    ['1ba5ca463447b379cdd39d266942dc0f7171215dbf502454e281da4ccd86f8ea', '1.1.0-rc2'],
    ['cc4a0d6ce968fbaa99fe7653b02b80a083d18f1423c27f4f5376a07f01adc863', '1.1.0-rc1']
  ];

  function el(tag, className, text) {
    var node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
  }

  // An SVG element with its attributes, appended to parent when one is given.
  function svg(tag, attributes, parent) {
    var node = document.createElementNS('http://www.w3.org/2000/svg', tag);
    Object.keys(attributes).forEach(function (name) { node.setAttribute(name, attributes[name]); });
    if (parent) parent.appendChild(node);
    return node;
  }

  function plural(count, one, many) { return count + ' ' + (count === 1 ? one : many); }
  // A place as words say it: 1st, 2nd, 3rd, 11th, 212th.
  function ordinal(place) {
    var tens = place % 100;
    if (tens >= 11 && tens <= 13) return place + 'th';
    return place + (['th', 'st', 'nd', 'rd'][place % 10] || 'th');
  }

  // Copies text and says so in the status element: done on success, failed
  // when neither the clipboard nor the old copy command works. The fallback
  // textarea is hidden by the offscreen class, or by inline style when the
  // page has no such class use (inline true).
  function copy(status, text, done, failed, inline) {
    function fallback() {
      var area = document.createElement('textarea');
      area.value = text;
      area.setAttribute('readonly', '');
      if (inline) {
        area.style.position = 'fixed';
        area.style.opacity = '0';
      } else {
        area.className = 'offscreen';
      }
      document.body.appendChild(area);
      area.select();
      var ok = false;
      try { ok = document.execCommand('copy'); } catch (error) { ok = false; }
      document.body.removeChild(area);
      status.textContent = ok ? done : failed;
    }
    if (navigator.clipboard && window.isSecureContext) {
      navigator.clipboard.writeText(text).then(function () { status.textContent = done; }, fallback);
    } else {
      fallback();
    }
  }

  window.EmberSite = {
    STABLE_VERSION: STABLE_VERSION, VERSIONS: VERSIONS,
    el: el, svg: svg, plural: plural, ordinal: ordinal, copy: copy
  };
}());
