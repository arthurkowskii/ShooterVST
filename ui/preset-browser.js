/* Shooter Kit preset browser overlay.
   The native processor owns every file and the current preset identity. This
   module only renders an opaque-id library payload and sends explicit ops. */
(() => {
  'use strict';

  const MAX_TAGS = 8;
  let options = null;
  let overlay = null;
  let refs = {};
  let opener = null;
  let isOpen = false;
  let summary = null;

  const S = {
    library: null,
    selectedId: null,
    collectionId: 'all',
    tab: 'all',
    tag: '',
    search: '',
    sort: 'name',
    mode: 'details',
    detailMode: 'view',
    detailError: '',
    collectionForm: null,
    metaDraft: null,
    save: { collectionId: 'root', name: '', collision: null, confirm: false, error: '' },
    loading: false,
    busy: false,
    status: '',
    statusKind: 'neutral'
  };

  const el = (tag, props, ...children) => {
    const node = document.createElement(tag);
    for (const [key, value] of Object.entries(props || {})) {
      if (value == null || value === false) continue;
      if (key === 'class') node.className = value;
      else if (key === 'text') node.textContent = value;
      else if (key.startsWith('on') && typeof value === 'function')
        node.addEventListener(key.slice(2), value);
      else node.setAttribute(key, value === true ? '' : String(value));
    }
    for (const child of children.flat(3)) {
      if (child == null || child === false) continue;
      node.append(child instanceof Node ? child : document.createTextNode(String(child)));
    }
    return node;
  };

  const clearNode = node => { while (node.firstChild) node.removeChild(node.firstChild); };
  const plural = (n, one, many) => `${n} ${n === 1 ? one : many}`;

  const readLibrary = data => {
    if (!data || typeof data !== 'object' || !Array.isArray(data.presets)
        || !Array.isArray(data.collections)) return null;

    const seen = new Set();
    const presets = [];

    for (const item of data.presets) {
      if (!item || typeof item.id !== 'string' || !item.id || seen.has(item.id)) continue;
      seen.add(item.id);
      presets.push({
        id: item.id,
        name: typeof item.name === 'string' ? item.name : 'Untitled',
        collectionId: typeof item.collectionId === 'string' ? item.collectionId : 'root',
        collection: typeof item.collection === 'string' ? item.collection : 'Unfiled',
        tags: Array.isArray(item.tags) ? item.tags.filter(tag => typeof tag === 'string') : [],
        favorite: item.favorite === true,
        author: typeof item.author === 'string' ? item.author : '',
        description: typeof item.description === 'string' ? item.description : '',
        valid: item.valid !== false,
        modified: Number.isFinite(item.modified) ? item.modified : 0
      });
    }

    const collections = data.collections
      .filter(item => item && typeof item.id === 'string' && typeof item.name === 'string')
      .map(item => ({
        id: item.id,
        name: item.name,
        isRoot: item.isRoot === true,
        count: Number.isFinite(item.count) ? item.count : 0
      }));

    const current = data.current && typeof data.current === 'object' ? {
      id: typeof data.current.id === 'string' ? data.current.id : '',
      name: typeof data.current.name === 'string' ? data.current.name : 'No preset',
      collection: typeof data.current.collection === 'string' ? data.current.collection : '',
      collectionId: typeof data.current.collectionId === 'string' ? data.current.collectionId : '',
      exists: data.current.exists === true
    } : { id: '', name: 'No preset', collection: '', collectionId: '', exists: false };

    return { presets, collections, current };
  };

  const presets = () => S.library?.presets || [];
  const collections = () => S.library?.collections || [];
  const current = () => S.library?.current || { id: '', name: 'No preset' };
  const presetById = id => presets().find(preset => preset.id === id) || null;
  const collectionById = id => collections().find(collection => collection.id === id) || null;
  const selectedPreset = () => presetById(S.selectedId);

  const setStatus = (text, kind = 'neutral') => {
    S.status = text || '';
    S.statusKind = kind;
    renderStatus();
  };

  const allTags = () => {
    const map = new Map();
    for (const preset of presets())
      for (const tag of preset.tags) {
        const key = tag.toLowerCase();
        const entry = map.get(key) || { name: tag, count: 0 };
        entry.count += 1;
        map.set(key, entry);
      }
    return [...map.values()].sort((a, b) =>
      b.count - a.count || a.name.localeCompare(b.name));
  };

  const filteredPresets = () => {
    let list = presets().slice();

    if (S.collectionId !== 'all')
      list = list.filter(preset => preset.collectionId === S.collectionId);

    if (S.tab === 'favorites')
      list = list.filter(preset => preset.favorite);

    if (S.tag) {
      const tag = S.tag.toLowerCase();
      list = list.filter(preset => preset.tags.some(item => item.toLowerCase() === tag));
    }

    const query = S.search.trim().toLowerCase();
    if (query) {
      list = list.filter(preset => {
        const haystack = [preset.name, preset.author, ...preset.tags];
        return haystack.some(value => value.toLowerCase().includes(query));
      });
    }

    const byName = (a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: 'base' });
    if (S.sort === 'name-desc') list.sort((a, b) => byName(b, a));
    else if (S.sort === 'recent') list.sort((a, b) =>
      b.modified - a.modified || byName(a, b));
    else if (S.sort === 'collection') list.sort((a, b) =>
      a.collection.localeCompare(b.collection, undefined, { sensitivity: 'base' })
      || byName(a, b));
    else list.sort(byName);

    return list;
  };

  const defaultSaveCollection = () => {
    const cur = current();
    if (cur.collectionId && collectionById(cur.collectionId)) return cur.collectionId;
    const match = cur.id ? presetById(cur.id) : null;
    if (match && collectionById(match.collectionId)) return match.collectionId;
    return 'root';
  };

  const defaultSaveName = () => {
    const cur = current();
    if (!cur.name || cur.name === 'No preset') return 'My Kit';
    let base = cur.name;
    const suffix = ' Copy';
    if (base.length + suffix.length > 64) base = base.slice(0, 64 - suffix.length);
    return base + suffix;
  };

  const setSelected = id => {
    if (S.selectedId !== id) {
      S.selectedId = id;
      S.detailMode = 'view';
      S.detailError = '';
      S.metaDraft = null;
    }
    renderList();
    renderDetails();
  };

  const applyLibrary = (data, selectId = null) => {
    const next = readLibrary(data);
    if (!next) return false;

    S.library = next;
    const ids = new Set(next.presets.map(preset => preset.id));

    if (selectId && ids.has(selectId)) S.selectedId = selectId;
    else if (S.selectedId && ids.has(S.selectedId)) { /* keep */ }
    else if (next.current.id && ids.has(next.current.id)) S.selectedId = next.current.id;
    else S.selectedId = next.presets[0]?.id || null;

    if (S.tag && !allTags().some(tag => tag.name.toLowerCase() === S.tag.toLowerCase()))
      S.tag = '';

    if (S.collectionId !== 'all' && !collectionById(S.collectionId))
      S.collectionId = 'all';

    if (!collectionById(S.save.collectionId))
      S.save.collectionId = defaultSaveCollection();

    if (S.metaDraft && S.metaDraft.id !== S.selectedId)
      S.metaDraft = null;

    overlay.dataset.ready = 'true';
    overlay.dataset.state = next.presets.length ? 'populated' : 'empty';
    document.documentElement.dataset.shpReady = 'true';

    if (typeof options?.onLibrary === 'function')
      options.onLibrary(next);

    return true;
  };

  const setBusy = value => {
    S.busy = value;
    if (!overlay) return;
    overlay.dataset.busy = value ? 'true' : '';
    refs.dialog.setAttribute('aria-busy', value ? 'true' : 'false');
    for (const node of overlay.querySelectorAll('button, select')) node.disabled = value;
  };

  const focusable = () => [...refs.dialog.querySelectorAll(
    'button:not([disabled]), input:not([disabled]), select:not([disabled]), ' +
    'textarea:not([disabled]), [tabindex]:not([tabindex="-1"])'
  )].filter(node => node.offsetWidth > 0 || node.offsetHeight > 0);

  const trapTab = event => {
    const nodes = focusable();
    if (!nodes.length) return;
    const first = nodes[0];
    const last = nodes[nodes.length - 1];
    if (event.shiftKey && document.activeElement === first) {
      event.preventDefault();
      last.focus();
    } else if (!event.shiftKey && document.activeElement === last) {
      event.preventDefault();
      first.focus();
    }
  };

  const open = () => {
    if (!overlay) return;
    if (isOpen) {
      refs.search.focus();
      return;
    }
    opener = document.activeElement instanceof HTMLElement && document.activeElement !== document.body
      ? document.activeElement : summary;
    isOpen = true;
    overlay.hidden = false;
    overlay.dataset.open = 'true';
    document.documentElement.dataset.shpOpen = 'true';
    summary?.setAttribute('aria-expanded', 'true');
    const menu = document.querySelector('#preset-menu');
    if (menu) menu.open = false;
    S.mode = 'details';
    S.detailMode = 'view';
    S.detailError = '';
    S.collectionForm = null;
    renderAll();
    refresh({ quiet: false }).then(() => {
      if (isOpen) {
        refs.search.focus();
        refs.search.select?.();
      }
    });
  };

  const close = () => {
    if (!overlay || !isOpen) return;
    isOpen = false;
    overlay.hidden = true;
    delete overlay.dataset.open;
    delete document.documentElement.dataset.shpOpen;
    summary?.setAttribute('aria-expanded', 'false');
    const target = opener && opener.isConnected ? opener : summary;
    target?.focus?.();
  };

  const startSave = () => {
    S.mode = 'save';
    S.detailMode = 'view';
    S.detailError = '';
    S.save = {
      collectionId: defaultSaveCollection(),
      name: defaultSaveName(),
      collision: null,
      confirm: false,
      error: ''
    };
    renderAll();
    requestAnimationFrame(() => {
      const input = refs.details.querySelector('[data-shp-save-name]');
      if (input) { input.focus(); input.select(); }
    });
  };

  const toggleFavorite = async id => {
    const preset = presetById(id);
    if (!preset || S.busy) return;
    if (!preset.valid) {
      setStatus('This preset file is not readable.', 'error');
      return;
    }
    setBusy(true);
    try {
      const result = await options.call('preset-meta', id, preset.tags, !preset.favorite,
                                         preset.author, preset.description);
      if (!result || result.ok !== true) {
        setStatus(result?.message || 'Cannot update the favorite.', 'error');
        return;
      }
      applyLibrary(result.library, S.selectedId);
      setStatus(preset.favorite ? 'Removed from favorites.' : 'Added to favorites.', 'success');
    } catch (error) {
      setStatus(error?.message || 'Cannot update the favorite.', 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const loadSelected = async () => {
    const preset = selectedPreset();
    if (!preset || !preset.valid || S.busy) return;
    setBusy(true);
    setStatus(`Loading "${preset.name}"...`);
    try {
      const result = options.loadPreset
        ? await options.loadPreset(preset.id)
        : await options.call('preset-load', preset.id);
      if (!result || result.ok !== true) {
        setStatus(result?.message || 'Cannot load this preset.', 'error');
        return;
      }
      if (result.library) applyLibrary(result.library, preset.id);
      setStatus(`Loaded "${preset.name}".`, 'success');
    } catch (error) {
      setStatus(error?.message || 'Cannot load this preset.', 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const duplicateSelected = async () => {
    const preset = selectedPreset();
    if (!preset || !preset.valid || S.busy) return;
    setBusy(true);
    setStatus('Duplicating preset...');
    try {
      const result = await options.call('preset-duplicate', preset.id);
      if (!result || result.ok !== true) {
        setStatus(result?.message || 'Cannot duplicate this preset.', 'error');
        return;
      }
      applyLibrary(result.library, result.id);
      S.detailMode = 'view';
      S.detailError = '';
      setStatus(`Duplicated as "${result.name}".`, 'success');
    } catch (error) {
      setStatus(error?.message || 'Cannot duplicate this preset.', 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const saveCurrent = async overwrite => {
    if (S.busy) return;
    const name = S.save.name.trim();
    if (!name) {
      S.save.error = 'Name is required.';
      renderDetails();
      setStatus('Name is required.', 'error');
      return;
    }

    setBusy(true);
    setStatus(overwrite ? 'Replacing preset...' : 'Saving preset...');
    try {
      if (typeof options?.beforeSave === 'function') await options.beforeSave();
      const result = await options.call('preset-save-as', S.save.collectionId, name,
                                        overwrite === true);
      if (!result || result.ok !== true) {
        if (result?.code === 'collision' && !overwrite) {
          S.save.collision = {
            name,
            collection: result.collection || collectionById(S.save.collectionId)?.name || '',
            message: result.message || 'A preset with this name already exists.'
          };
          S.save.confirm = false;
          S.save.error = '';
        } else {
          S.save.error = result?.message || 'Cannot save this preset.';
        }
        setStatus(result?.message || 'Cannot save this preset.', 'error');
        return;
      }
      applyLibrary(result.library, result.id);
      S.mode = 'details';
      S.detailMode = 'view';
      S.detailError = '';
      S.save.collision = null;
      S.save.confirm = false;
      setStatus(`Saved "${result.name}" in ${result.collection}.`, 'success');
    } catch (error) {
      S.save.error = error?.message || 'Cannot save this preset.';
      setStatus(S.save.error, 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const renameSelected = async () => {
    const preset = selectedPreset();
    if (!preset || S.busy) return;
    const value = S.detailMode === 'rename' ? S.renameValue : '';
    const name = (value == null ? preset.name : value).trim();
    if (!name) {
      S.detailError = 'Name is required.';
      renderDetails();
      return;
    }

    setBusy(true);
    setStatus('Renaming preset...');
    try {
      const result = await options.call('preset-rename', preset.id, name);
      if (!result || result.ok !== true) {
        S.detailError = result?.message || 'Cannot rename this preset.';
        setStatus(S.detailError, 'error');
        return;
      }
      applyLibrary(result.library, result.id);
      S.detailMode = 'view';
      S.detailError = '';
      setStatus(`Renamed to "${result.name}".`, 'success');
    } catch (error) {
      S.detailError = error?.message || 'Cannot rename this preset.';
      setStatus(S.detailError, 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const moveSelected = async () => {
    const preset = selectedPreset();
    if (!preset || S.busy) return;
    const target = S.moveValue || collections().find(collection =>
      collection.id !== preset.collectionId)?.id;
    if (!target) {
      S.detailError = 'No other collection is available.';
      renderDetails();
      return;
    }

    setBusy(true);
    setStatus('Moving preset...');
    try {
      const result = await options.call('preset-move', preset.id, target);
      if (!result || result.ok !== true) {
        S.detailError = result?.message || 'Cannot move this preset.';
        setStatus(S.detailError, 'error');
        return;
      }
      applyLibrary(result.library, result.id);
      S.collectionId = result.collectionId || S.collectionId;
      S.detailMode = 'view';
      S.detailError = '';
      setStatus(`Moved to ${result.collection}.`, 'success');
    } catch (error) {
      S.detailError = error?.message || 'Cannot move this preset.';
      setStatus(S.detailError, 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const saveMetadata = async () => {
    const preset = selectedPreset();
    if (!preset || S.busy) return;
    if (!preset.valid) {
      setStatus('This preset file is not readable.', 'error');
      return;
    }
    const draft = S.metaDraft && S.metaDraft.id === preset.id ? S.metaDraft : null;
    const tagsText = draft ? draft.tags : preset.tags.join(', ');
    const author = draft ? draft.author : preset.author;
    const description = draft ? draft.description : preset.description;
    const tags = tagsText.split(',').map(tag => tag.trim()).filter(Boolean);

    if (tags.length > MAX_TAGS) {
      S.detailError = `Use at most ${MAX_TAGS} tags.`;
      renderDetails();
      setStatus(S.detailError, 'error');
      return;
    }

    setBusy(true);
    setStatus('Saving preset details...');
    try {
      const result = await options.call('preset-meta', preset.id, tags, preset.favorite,
                                        author, description);
      if (!result || result.ok !== true) {
        S.detailError = result?.message || 'Cannot save preset details.';
        setStatus(S.detailError, 'error');
        return;
      }
      S.metaDraft = null;
      applyLibrary(result.library, preset.id);
      S.detailError = '';
      setStatus('Preset details saved. The current kit was not reloaded.', 'success');
    } catch (error) {
      S.detailError = error?.message || 'Cannot save preset details.';
      setStatus(S.detailError, 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const createCollection = async () => {
    if (!S.collectionForm || S.collectionForm.mode !== 'create' || S.busy) return;
    const name = S.collectionForm.value.trim();
    if (!name) {
      S.collectionForm.error = 'Name is required.';
      renderCollections();
      return;
    }

    setBusy(true);
    setStatus('Creating collection...');
    try {
      const result = await options.call('collection-create', name);
      if (!result || result.ok !== true) {
        S.collectionForm.error = result?.message || 'Cannot create this collection.';
        setStatus(S.collectionForm.error, 'error');
        return;
      }
      applyLibrary(result.library, S.selectedId);
      S.collectionId = result.id;
      S.collectionForm = null;
      setStatus(`Created collection "${result.name}".`, 'success');
    } catch (error) {
      S.collectionForm.error = error?.message || 'Cannot create this collection.';
      setStatus(S.collectionForm.error, 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const renameCollection = async () => {
    if (!S.collectionForm || S.collectionForm.mode !== 'rename' || S.busy) return;
    const name = S.collectionForm.value.trim();
    if (!name) {
      S.collectionForm.error = 'Name is required.';
      renderCollections();
      return;
    }

    setBusy(true);
    setStatus('Renaming collection...');
    try {
      const result = await options.call('collection-rename', S.collectionForm.id, name);
      if (!result || result.ok !== true) {
        S.collectionForm.error = result?.message || 'Cannot rename this collection.';
        setStatus(S.collectionForm.error, 'error');
        return;
      }
      applyLibrary(result.library, S.selectedId);
      S.collectionId = result.id;
      S.collectionForm = null;
      setStatus(`Renamed collection to "${result.name}".`, 'success');
    } catch (error) {
      S.collectionForm.error = error?.message || 'Cannot rename this collection.';
      setStatus(S.collectionForm.error, 'error');
    } finally {
      setBusy(false);
      renderAll();
    }
  };

  const refresh = async ({ quiet = true } = {}) => {
    if (!options || S.loading) return;
    S.loading = true;
    if (!quiet) setStatus('Loading preset library...');
    renderHeader();
    renderListStatus();
    try {
      const data = await options.call('preset-library');
      if (!applyLibrary(data, null)) throw new Error('The preset library returned an invalid payload.');
      if (!quiet) setStatus('Library loaded.');
    } catch (error) {
      setStatus(error?.message || 'Cannot read the preset library.', 'error');
    } finally {
      S.loading = false;
      overlay.dataset.ready = 'true';
      document.documentElement.dataset.shpReady = 'true';
      renderAll();
    }
  };

  const renderStatus = () => {
    if (!refs.status) return;
    refs.status.textContent = S.status;
    refs.status.dataset.kind = S.statusKind;
    const list = filteredPresets();
    refs.count.textContent = `${list.length} / ${presets().length} presets`;
  };

  const renderHeader = () => {
    if (!refs.sub) return;
    const folders = collections().filter(collection => !collection.isRoot).length;
    refs.sub.textContent = S.loading
      ? 'Loading preset library...'
      : `${plural(presets().length, 'preset', 'presets')}  |  ${plural(folders, 'folder', 'folders')}  |  stored locally`;
    if (refs.refresh) refs.refresh.disabled = S.busy;
    if (refs.saveNew) refs.saveNew.disabled = S.busy;
  };

  const renderTabs = () => {
    for (const tab of refs.tabs) {
      const selected = tab.dataset.shpTab === S.tab;
      tab.setAttribute('aria-selected', selected ? 'true' : 'false');
      tab.disabled = S.busy;
    }
  };

  const renderTagBar = () => {
    clearNode(refs.tagbar);
    refs.tagbar.append(el('span', { class: 'shp-tag-label', text: 'Tags' }));
    const tags = allTags();
    if (!tags.length) {
      refs.tagbar.append(el('span', { class: 'shp-form-note', text: 'No tags yet. Add tags in preset details.' }));
      return;
    }
    if (S.tag) {
      refs.tagbar.append(el('button', {
        class: 'shp-chip',
        type: 'button',
        'data-clear': '',
        'aria-pressed': 'true',
        text: 'All tags \u00d7',
        onclick: () => { S.tag = ''; renderTagBar(); renderList(); }
      }));
    }
    for (const tag of tags) {
      const active = S.tag.toLowerCase() === tag.name.toLowerCase();
      refs.tagbar.append(el('button', {
        class: 'shp-chip',
        type: 'button',
        'aria-pressed': active ? 'true' : 'false',
        title: `${tag.count} ${tag.count === 1 ? 'preset' : 'presets'}`,
        text: `${tag.name} (${tag.count})`,
        onclick: () => {
          S.tag = active ? '' : tag.name;
          renderTagBar();
          renderList();
        }
      }));
    }
  };

  const renderCollections = () => {
    clearNode(refs.collections);
    const total = presets().length;

    refs.collections.append(el('button', {
      class: 'shp-col-item',
      type: 'button',
      'aria-selected': S.collectionId === 'all' ? 'true' : 'false',
      onclick: () => {
        S.collectionId = 'all';
        S.collectionForm = null;
        renderCollections();
        renderList();
      }
    }, el('span', { class: 'shp-col-name', text: 'All presets' }),
       el('span', { class: 'shp-col-count', text: String(total) })));

    for (const collection of collections()) {
      refs.collections.append(el('button', {
        class: 'shp-col-item',
        type: 'button',
        'aria-selected': S.collectionId === collection.id ? 'true' : 'false',
        title: collection.isRoot ? 'Legacy root-level presets' : collection.name,
        onclick: () => {
          S.collectionId = collection.id;
          S.collectionForm = null;
          renderCollections();
          renderList();
        }
      }, el('span', { class: 'shp-col-name', text: collection.name }),
         el('span', { class: 'shp-col-count', text: String(collection.count) })));
    }

    const selectedCollection = S.collectionId !== 'all' ? collectionById(S.collectionId) : null;
    refs.newCollection.disabled = S.busy;
    refs.renameCollection.disabled = S.busy || !selectedCollection || selectedCollection.isRoot;

    if (!S.collectionForm) return;

    const form = S.collectionForm;
    const input = el('input', {
      type: 'text',
      maxlength: '64',
      value: form.value || '',
      'aria-label': form.mode === 'create' ? 'New collection name' : 'Collection name',
      oninput: event => { form.value = event.target.value; }
    });
    const error = el('p', { class: 'shp-form-error', text: form.error || '' });
    const submit = el('button', {
      class: 'shp-button',
      type: 'button',
      'data-primary': '',
      text: form.mode === 'create' ? 'Create' : 'Rename',
      onclick: form.mode === 'create' ? createCollection : renameCollection
    });
    const cancel = el('button', {
      class: 'shp-button',
      type: 'button',
      text: 'Cancel',
      onclick: () => { S.collectionForm = null; renderCollections(); }
    });
    refs.collections.append(el('div', { class: 'shp-inline-form' },
      el('label', {}, form.mode === 'create' ? 'New collection' : 'Rename collection', input),
      error,
      el('div', { class: 'shp-inline-row' }, submit, cancel)));
    requestAnimationFrame(() => input.focus());
  };

  const renderListStatus = () => {
    if (!refs.listStatus) return;
    if (S.loading) {
      refs.listStatus.textContent = 'Loading preset library...';
      return;
    }
    const visible = filteredPresets().length;
    const total = presets().length;
    refs.listStatus.textContent = total === 0
      ? 'No presets on disk yet.'
      : `${visible} of ${total} shown`;
  };

  const emptyState = () => {
    if (presets().length === 0) {
      return el('div', { class: 'shp-empty' },
        el('strong', { text: 'No presets yet' }),
        el('p', { text: 'Save the current kit as your first preset. Collections, tags and favorites are stored on disk and survive reopen.' }),
        el('button', {
          class: 'shp-button',
          type: 'button',
          'data-primary': '',
          text: 'Save current kit as a preset',
          onclick: startSave
        }));
    }
    return el('div', { class: 'shp-empty' },
      el('strong', { text: 'No presets match' }),
      el('p', { text: 'Change the search, tag, favorites or collection filter.' }),
      el('button', {
        class: 'shp-button',
        type: 'button',
        text: 'Clear filters',
        onclick: () => {
          S.search = '';
          S.tag = '';
          S.tab = 'all';
          S.collectionId = 'all';
          refs.search.value = '';
          renderAll();
        }
      }));
  };

  const rowMeta = preset => {
    const parts = [el('span', { text: preset.collection })];
    if (preset.author) parts.push(el('span', { text: preset.author }));
    for (const tag of preset.tags.slice(0, 3))
      parts.push(el('span', { class: 'shp-row-tag', text: `#${tag}` }));
    if (preset.tags.length > 3)
      parts.push(el('span', { class: 'shp-row-tag', text: `+${preset.tags.length - 3}` }));
    return el('div', { class: 'shp-row-meta' }, parts);
  };

  const renderList = () => {
    clearNode(refs.list);
    const list = filteredPresets();
    refs.list.dataset.count = String(list.length);

    if (!list.length) {
      refs.list.append(emptyState());
      renderListStatus();
      renderStatus();
      return;
    }

    list.forEach((preset, index) => {
      const selected = preset.id === S.selectedId;
      const isCurrent = preset.id === current().id;
      const heart = el('button', {
        class: 'shp-row-heart',
        type: 'button',
        'aria-pressed': preset.favorite ? 'true' : 'false',
        'aria-label': preset.favorite ? 'Remove from favorites' : 'Add to favorites',
        title: preset.favorite ? 'Remove from favorites' : 'Add to favorites',
        text: preset.favorite ? '\u2605' : '\u2606',
        disabled: !preset.valid,
        onclick: event => { event.stopPropagation(); toggleFavorite(preset.id); }
      });

      const badges = el('div', { class: 'shp-row-badges' });
      if (isCurrent) badges.append(el('span', { class: 'shp-badge', 'data-current': '', text: 'Current' }));
      if (!preset.valid) badges.append(el('span', { class: 'shp-badge', 'data-invalid': '', text: 'Unreadable' }));

      const row = el('div', {
        class: 'shp-row',
        role: 'option',
        id: `shp-row-${index}`,
        'data-id': preset.id,
        'aria-selected': selected ? 'true' : 'false',
        tabindex: '-1',
        onclick: () => { setSelected(preset.id); refs.list.focus(); },
        ondblclick: () => { setSelected(preset.id); loadSelected(); }
      }, heart,
         el('div', { class: 'shp-row-body' },
           el('span', { class: 'shp-row-name', text: preset.name }),
           rowMeta(preset)),
         badges);

      refs.list.append(row);
    });

    const selectedRow = [...refs.list.querySelectorAll('.shp-row')]
      .find(row => row.dataset.id === S.selectedId);
    if (selectedRow) {
      refs.list.setAttribute('aria-activedescendant', selectedRow.id);
      selectedRow.scrollIntoView({ block: 'nearest' });
    } else {
      refs.list.removeAttribute('aria-activedescendant');
    }
    renderListStatus();
    renderStatus();
  };

  const renderDetailsEmpty = () => {
    refs.details.dataset.empty = 'true';
    refs.details.dataset.preset = '';
    clearNode(refs.details);
    refs.details.append(el('div', { class: 'shp-detail-empty' },
      el('strong', { text: 'Select a preset' }),
      el('p', { text: 'Details stay read-only until you press Load. Selecting never changes the current kit.' })));
  };

  const renderSaveDetails = () => {
    delete refs.details.dataset.empty;
    refs.details.dataset.preset = '';
    clearNode(refs.details);

    const optionsList = collections();
    if (!collectionById(S.save.collectionId)) S.save.collectionId = defaultSaveCollection();

    const select = el('select', {
      'aria-label': 'Collection for the new preset',
      'data-shp-save-collection': '',
      onchange: event => { S.save.collectionId = event.target.value; }
    }, optionsList.map(collection => el('option', {
      value: collection.id,
      selected: collection.id === S.save.collectionId
    }, `${collection.name} (${collection.count})`)));

    const input = el('input', {
      type: 'text',
      maxlength: '64',
      value: S.save.name,
      'data-shp-save-name': '',
      'aria-label': 'New preset name',
      oninput: event => { S.save.name = event.target.value; }
    });

    const error = el('p', { class: 'shp-form-error', text: S.save.error || '' });

    const buttons = el('div', { class: 'shp-action-grid' },
      el('button', {
        class: 'shp-button',
        type: 'button',
        'data-primary': '',
        text: 'Save as new',
        disabled: S.busy || !S.save.name.trim(),
        onclick: () => saveCurrent(false)
      }),
      el('button', {
        class: 'shp-button',
        type: 'button',
        text: 'Cancel',
        onclick: () => { S.mode = 'details'; S.save.error = ''; S.save.collision = null; renderAll(); }
      }));

    refs.details.append(
      el('div', { class: 'shp-detail-head' },
        el('div', {},
          el('h3', { class: 'shp-detail-name', text: 'Save current kit' }),
          el('p', { class: 'shp-detail-sub', text: 'A new preset file, not a replacement.' }))),
      el('div', { class: 'shp-detail-section' },
        el('p', { class: 'shp-form-note', text: 'Stores sample references, edits, lanes, mix, insert chains and global controls.' }),
        el('div', { class: 'shp-detail-form' },
          el('label', { class: 'shp-field' }, el('span', { text: 'Collection' }), select),
          el('label', { class: 'shp-field' }, el('span', { text: 'Preset name' }), input),
          error,
          buttons)));

    if (S.save.collision) {
      const collision = S.save.collision;
      const block = el('div', { class: 'shp-detail-section' },
        el('h4', { text: 'Name already exists' }),
        el('p', { class: 'shp-form-error', text: collision.message }));

      if (!S.save.confirm) {
        block.append(
          el('p', { class: 'shp-form-note', text: 'Nothing has been overwritten. Choose another name, or explicitly replace the existing preset.' }),
          el('div', { class: 'shp-action-grid' },
            el('button', {
              class: 'shp-button',
              type: 'button',
              'data-danger': '',
              text: 'Replace existing preset...',
              onclick: () => { S.save.confirm = true; renderDetails(); }
            }),
            el('button', {
              class: 'shp-button',
              type: 'button',
              text: 'Keep both',
              onclick: () => { S.save.collision = null; S.save.confirm = false; renderDetails(); }
            })));
      } else {
        block.append(
          el('p', { class: 'shp-form-error', text: `Confirm replacing "${collision.name}" in ${collision.collection}. This cannot be undone.` }),
          el('div', { class: 'shp-action-grid' },
            el('button', {
              class: 'shp-button',
              type: 'button',
              'data-confirm': '',
              text: 'Confirm replace',
              onclick: () => saveCurrent(true)
            }),
            el('button', {
              class: 'shp-button',
              type: 'button',
              text: 'Cancel',
              onclick: () => { S.save.confirm = false; renderDetails(); }
            })));
      }
      refs.details.append(block);
    }
  };

  const metaDraftFor = preset => {
    if (S.metaDraft && S.metaDraft.id === preset.id) return S.metaDraft;
    return {
      id: preset.id,
      tags: preset.tags.join(', '),
      author: preset.author,
      description: preset.description
    };
  };

  const renderDetailsPreset = preset => {
    delete refs.details.dataset.empty;
    refs.details.dataset.preset = preset.id;
    clearNode(refs.details);

    const draft = metaDraftFor(preset);
    const isCurrent = preset.id === current().id;

    const star = el('button', {
      class: 'shp-icon-button',
      type: 'button',
      'aria-pressed': preset.favorite ? 'true' : 'false',
      'aria-label': preset.favorite ? 'Remove from favorites' : 'Add to favorites',
      title: preset.favorite ? 'Remove from favorites' : 'Add to favorites',
      text: preset.favorite ? '\u2605' : '\u2606',
      disabled: S.busy || !preset.valid,
      onclick: () => toggleFavorite(preset.id)
    });

    const head = el('div', { class: 'shp-detail-head' },
      el('div', {},
        el('h3', { class: 'shp-detail-name', text: preset.name }),
        el('p', { class: 'shp-detail-sub' },
          preset.collection,
          isCurrent ? '  |  Current preset' : '')),
      star);

    const tags = el('div', { class: 'shp-detail-tags' },
      preset.tags.length
        ? preset.tags.map(tag => el('span', { class: 'shp-detail-tag', text: tag }))
        : el('span', { class: 'shp-detail-tag', 'data-none': '', text: 'No tags' }));

    const details = el('div', { class: 'shp-detail-section' },
      el('h4', { text: 'Details' }),
      el('dl', { class: 'shp-meta-list' },
        el('dt', { text: 'Collection' }), el('dd', { text: preset.collection }),
        el('dt', { text: 'Author' }),
        el('dd', preset.author ? { text: preset.author } : { 'data-unset': '', text: 'Not set' }),
        el('dt', { text: 'Description' }),
        el('dd', preset.description ? { text: preset.description } : { 'data-unset': '', text: 'No description' }),
        el('dt', { text: 'Tags' }), el('dd', {}, tags)));

    const note = preset.valid ? null : el('p', {
      class: 'shp-form-error',
      text: 'This preset file is unreadable. It stays on disk untouched; fix or remove it outside the plugin.'
    });

    const editForm = el('div', { class: 'shp-detail-section' },
      el('h4', { text: 'Edit tags and notes' }),
      el('div', { class: 'shp-detail-form' },
        el('label', { class: 'shp-field' },
          el('span', { text: 'Tags (comma separated)' }),
          el('input', {
            type: 'text',
            value: draft.tags,
            maxlength: '220',
            'aria-label': 'Preset tags',
            disabled: S.busy || !preset.valid,
            oninput: event => {
              const merged = S.metaDraft && S.metaDraft.id === preset.id
                ? { ...S.metaDraft } : { ...draft };
              merged.tags = event.target.value;
              S.metaDraft = merged;
            }
          })),
        el('label', { class: 'shp-field' },
          el('span', { text: 'Author (optional)' }),
          el('input', {
            type: 'text',
            value: draft.author,
            maxlength: '64',
            'aria-label': 'Preset author',
            disabled: S.busy || !preset.valid,
            oninput: event => {
              const merged = S.metaDraft && S.metaDraft.id === preset.id
                ? { ...S.metaDraft } : { ...draft };
              merged.author = event.target.value;
              S.metaDraft = merged;
            }
          })),
        el('label', { class: 'shp-field' },
          el('span', { text: 'Description (optional)' }),
          el('textarea', {
            maxlength: '400',
            'aria-label': 'Preset description',
            disabled: S.busy || !preset.valid,
            oninput: event => {
              const merged = S.metaDraft && S.metaDraft.id === preset.id
                ? { ...S.metaDraft } : { ...draft };
              merged.description = event.target.value;
              S.metaDraft = merged;
            }
          }, draft.description)),
        el('p', { class: 'shp-form-note', text: 'Metadata edits never reload or change the current kit.' }),
        el('button', {
          class: 'shp-button',
          type: 'button',
          text: 'Save details',
          disabled: S.busy || !preset.valid,
          onclick: saveMetadata
        })));

    const loadButton = el('button', {
      class: 'shp-button',
      type: 'button',
      'data-primary': '',
      text: 'Load',
      title: 'Load this preset into the native engine',
      disabled: S.busy || !preset.valid,
      onclick: loadSelected
    });

    const duplicateButton = el('button', {
      class: 'shp-button',
      type: 'button',
      text: 'Duplicate',
      disabled: S.busy || !preset.valid,
      onclick: duplicateSelected
    });

    const renameButton = el('button', {
      class: 'shp-button',
      type: 'button',
      text: 'Rename...',
      disabled: S.busy || !preset.valid,
      onclick: () => {
        S.detailMode = S.detailMode === 'rename' ? 'view' : 'rename';
        S.detailError = '';
        S.renameValue = preset.name;
        renderDetails();
        requestAnimationFrame(() => {
          const input = refs.details.querySelector('[data-shp-rename]');
          if (input) { input.focus(); input.select(); }
        });
      }
    });

    const targets = collections().filter(collection => collection.id !== preset.collectionId);
    const moveButton = el('button', {
      class: 'shp-button',
      type: 'button',
      text: 'Move...',
      disabled: S.busy || !preset.valid || targets.length === 0,
      onclick: () => {
        S.detailMode = S.detailMode === 'move' ? 'view' : 'move';
        S.detailError = '';
        S.moveValue = targets[0]?.id || '';
        renderDetails();
        requestAnimationFrame(() => {
          const select = refs.details.querySelector('[data-shp-move-target]');
          if (select) select.focus();
        });
      }
    });

    const actions = el('div', { class: 'shp-detail-section' },
      el('h4', { text: 'Actions' }),
      el('div', { class: 'shp-action-grid' },
        loadButton,
        duplicateButton,
        renameButton,
        moveButton));

    let renameForm = null;
    if (S.detailMode === 'rename') {
      const input = el('input', {
        type: 'text',
        maxlength: '64',
        value: S.renameValue == null ? preset.name : S.renameValue,
        'data-shp-rename': '',
        'aria-label': 'New preset name',
        oninput: event => { S.renameValue = event.target.value; }
      });
      renameForm = el('div', { class: 'shp-detail-form' },
        el('label', { class: 'shp-field' }, el('span', { text: 'New name' }), input),
        el('p', { class: 'shp-form-error', text: S.detailError || '' }),
        el('div', { class: 'shp-action-grid' },
          el('button', {
            class: 'shp-button',
            type: 'button',
            'data-primary': '',
            text: 'Rename',
            onclick: renameSelected
          }),
          el('button', {
            class: 'shp-button',
            type: 'button',
            text: 'Cancel',
            onclick: () => { S.detailMode = 'view'; S.detailError = ''; renderDetails(); }
          })));
    }

    let moveForm = null;
    if (S.detailMode === 'move') {
      const select = el('select', {
        'data-shp-move-target': '',
        'aria-label': 'Target collection',
        onchange: event => { S.moveValue = event.target.value; }
      }, targets.map(collection => el('option', {
        value: collection.id,
        selected: collection.id === S.moveValue
      }, collection.name)));
      moveForm = el('div', { class: 'shp-detail-form' },
        el('label', { class: 'shp-field' }, el('span', { text: 'Move to collection' }), select),
        el('p', { class: 'shp-form-note', text: 'The preset file and its kit are moved without reloading the current kit.' }),
        el('p', { class: 'shp-form-error', text: S.detailError || '' }),
        el('div', { class: 'shp-action-grid' },
          el('button', {
            class: 'shp-button',
            type: 'button',
            'data-primary': '',
            text: 'Move',
            onclick: moveSelected
          }),
          el('button', {
            class: 'shp-button',
            type: 'button',
            text: 'Cancel',
            onclick: () => { S.detailMode = 'view'; S.detailError = ''; renderDetails(); }
          })));
    }

    refs.details.append(head, note || document.createDocumentFragment(), details, editForm, actions,
                        renameForm || document.createDocumentFragment(),
                        moveForm || document.createDocumentFragment());

    if (S.detailMode === 'view' && S.detailError)
      refs.details.append(el('p', { class: 'shp-form-error', text: S.detailError }));

    const previous = refs.details.dataset.lastPreset;
    if (previous !== preset.id) {
      refs.details.dataset.lastPreset = preset.id;
      refs.details.scrollTop = 0;
    }
  };

  const renderDetails = () => {
    if (!refs.details) return;
    if (S.mode === 'save') {
      renderSaveDetails();
      return;
    }
    const preset = selectedPreset();
    if (!preset) {
      renderDetailsEmpty();
      return;
    }
    renderDetailsPreset(preset);
  };

  const renderAll = () => {
    if (!overlay) return;
    overlay.dataset.mode = S.mode;
    overlay.dataset.selected = S.selectedId || '';
    renderHeader();
    renderTabs();
    renderTagBar();
    renderCollections();
    renderList();
    renderDetails();
    renderStatus();
    if (!refs.search.matches(':focus')) {
      const start = refs.search.selectionStart;
      const end = refs.search.selectionEnd;
      refs.search.value = S.search;
      if (start != null && end != null) refs.search.setSelectionRange(start, end);
    }
    if (refs.sort.value !== S.sort) refs.sort.value = S.sort;
  };

  const build = () => {
    overlay = el('div', { class: 'shp-overlay', hidden: true, 'data-shp-overlay': '' });
    overlay.innerHTML = `
      <div class="shp-dialog" role="dialog" aria-modal="true" aria-labelledby="shp-heading" tabindex="-1" data-shp-dialog>
        <header class="shp-head">
          <div class="shp-title-wrap">
            <h2 id="shp-heading">Presets</h2>
            <p class="shp-sub" data-shp-sub>Loading preset library...</p>
          </div>
          <div class="shp-head-actions">
            <button class="shp-button" type="button" data-shp-save-new>Save current as...</button>
            <button class="shp-button" type="button" data-shp-refresh>Refresh</button>
            <button class="shp-icon-button" type="button" data-shp-close aria-label="Close preset browser">\u00d7</button>
          </div>
        </header>
        <div class="shp-toolbar">
          <label class="shp-search">
            <span class="shp-visually-hidden">Search presets by name, tag or author</span>
            <input type="search" placeholder="Search names, tags, authors..." autocomplete="off" data-shp-search>
          </label>
          <div class="shp-tabs" role="tablist" aria-label="Preset filter">
            <button class="shp-tab" type="button" role="tab" data-shp-tab="all" aria-selected="true">All</button>
            <button class="shp-tab" type="button" role="tab" data-shp-tab="favorites" aria-selected="false">Favorites</button>
          </div>
          <label class="shp-sort">
            <span>Sort</span>
            <select data-shp-sort>
              <option value="name">Name A-Z</option>
              <option value="name-desc">Name Z-A</option>
              <option value="recent">Recent</option>
              <option value="collection">Collection</option>
            </select>
          </label>
        </div>
        <div class="shp-tagbar" data-shp-tags aria-label="Filter by tag"></div>
        <div class="shp-main">
          <aside class="shp-collections" aria-label="Collections">
            <div class="shp-col-head"><h3>Collections</h3></div>
            <div class="shp-col-list" data-shp-collections></div>
            <div class="shp-col-actions">
              <button class="shp-button" type="button" data-shp-new-collection>+ New folder</button>
              <button class="shp-button" type="button" data-shp-rename-collection>Rename folder...</button>
            </div>
          </aside>
          <section class="shp-list-panel" aria-label="Presets">
            <div class="shp-list-status" data-shp-list-status role="status"></div>
            <div class="shp-list" role="listbox" aria-label="Presets" tabindex="0" data-shp-list></div>
          </section>
          <aside class="shp-details" aria-label="Preset details" data-shp-details></aside>
        </div>
        <footer class="shp-foot">
          <p class="shp-status" role="status" aria-live="polite" data-shp-status></p>
          <span class="shp-count" data-shp-count></span>
        </footer>
      </div>`;

    document.body.append(overlay);

    refs = {
      dialog: overlay.querySelector('[data-shp-dialog]'),
      sub: overlay.querySelector('[data-shp-sub]'),
      search: overlay.querySelector('[data-shp-search]'),
      tabs: [...overlay.querySelectorAll('[data-shp-tab]')],
      sort: overlay.querySelector('[data-shp-sort]'),
      tagbar: overlay.querySelector('[data-shp-tags]'),
      collections: overlay.querySelector('[data-shp-collections]'),
      newCollection: overlay.querySelector('[data-shp-new-collection]'),
      renameCollection: overlay.querySelector('[data-shp-rename-collection]'),
      listStatus: overlay.querySelector('[data-shp-list-status]'),
      list: overlay.querySelector('[data-shp-list]'),
      details: overlay.querySelector('[data-shp-details]'),
      status: overlay.querySelector('[data-shp-status]'),
      count: overlay.querySelector('[data-shp-count]'),
      saveNew: overlay.querySelector('[data-shp-save-new]'),
      refresh: overlay.querySelector('[data-shp-refresh]'),
      close: overlay.querySelector('[data-shp-close]')
    };

    refs.close.addEventListener('click', close);
    refs.refresh.addEventListener('click', () => refresh({ quiet: false }));
    refs.saveNew.addEventListener('click', startSave);

    refs.search.addEventListener('input', event => {
      S.search = event.target.value;
      renderList();
    });
    refs.search.addEventListener('keydown', event => {
      if (event.key === 'ArrowDown') {
        event.preventDefault();
        refs.list.focus();
      }
    });

    for (const tab of refs.tabs) {
      tab.addEventListener('click', () => {
        S.tab = tab.dataset.shpTab;
        renderTabs();
        renderList();
      });
    }

    refs.sort.addEventListener('change', event => {
      S.sort = event.target.value;
      renderList();
    });

    refs.newCollection.addEventListener('click', () => {
      S.collectionForm = { mode: 'create', value: '', error: '' };
      renderCollections();
    });

    refs.renameCollection.addEventListener('click', () => {
      const selected = S.collectionId !== 'all' ? collectionById(S.collectionId) : null;
      if (!selected || selected.isRoot) return;
      S.collectionForm = { mode: 'rename', id: selected.id, value: selected.name, error: '' };
      renderCollections();
    });

    refs.list.addEventListener('keydown', event => {
      const list = filteredPresets();
      if (!list.length) return;
      let index = list.findIndex(preset => preset.id === S.selectedId);

      if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
        event.preventDefault();
        const delta = event.key === 'ArrowDown' ? 1 : -1;
        if (index < 0) {
          setSelected(list[delta > 0 ? 0 : list.length - 1].id);
          return;
        }
        const next = Math.max(0, Math.min(list.length - 1, index + delta));
        setSelected(list[next].id);
        return;
      }
      if (event.key === 'Home' || event.key === 'End') {
        event.preventDefault();
        setSelected(list[event.key === 'Home' ? 0 : list.length - 1].id);
        return;
      }
      if (event.key === 'Enter') {
        event.preventDefault();
        loadSelected();
      }
    });

    overlay.addEventListener('keydown', event => {
      if (event.key === 'Escape') {
        event.preventDefault();
        event.stopPropagation();
        close();
        return;
      }
      if (event.key === 'Tab') trapTab(event);
      event.stopPropagation();
    });
    overlay.addEventListener('keyup', event => event.stopPropagation());
    overlay.addEventListener('click', event => {
      if (event.target === overlay) close();
    });
  };

  const init = config => {
    options = config || {};
    if (typeof options.call !== 'function') {
      console.warn('ShooterPresetBrowser: missing native call bridge');
      return;
    }
    if (overlay) return;
    build();

    summary = document.querySelector('#preset-menu > summary');
    const panel = document.querySelector('#preset-menu-panel');
    if (panel) panel.replaceChildren();

    if (summary) {
      summary.setAttribute('aria-haspopup', 'dialog');
      summary.setAttribute('aria-expanded', 'false');
      summary.addEventListener('click', event => {
        event.preventDefault();
        event.stopImmediatePropagation();
        open();
      }, true);
    }

    const menu = document.querySelector('#preset-menu');
    if (menu) {
      menu.addEventListener('toggle', () => {
        if (menu.open) menu.open = false;
      });
    }
  };

  window.ShooterPresetBrowser = {
    init,
    open,
    close,
    isOpen: () => isOpen,
    refresh: () => refresh({ quiet: false })
  };
})();
