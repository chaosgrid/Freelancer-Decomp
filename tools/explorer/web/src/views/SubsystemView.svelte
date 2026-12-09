<script lang="ts">
  import { loadModuleDetail } from '../lib/data';
  import { fileHref, moduleHref, subsystemHref } from '../lib/router';
  import type { ModuleDetail, ModuleFileEntry, SubsystemNode } from '../lib/types';

  let { moduleName, subPath }: { moduleName: string; subPath: string } = $props();

  let detail = $state<ModuleDetail | null>(null);
  let error = $state<string | null>(null);

  $effect(() => {
    detail = null;
    error = null;
    loadModuleDetail(moduleName)
      .then((d) => { detail = d; })
      .catch((e) => { error = e instanceof Error ? e.message : String(e); });
  });

  let currentNode = $derived<SubsystemNode | null>(
    detail ? (detail.subsystems.find((s) => s.path === subPath) ?? null) : null
  );

  let childNodes = $derived<SubsystemNode[]>(
    detail && currentNode
      ? detail.subsystems.filter((s) => currentNode!.children.includes(s.path))
      : []
  );

  let directFiles = $derived<ModuleFileEntry[]>(
    detail ? detail.files.filter((f) => f.subsystem === subPath) : []
  );

  let nestedFiles = $derived<ModuleFileEntry[]>(
    detail
      ? detail.files.filter((f) =>
          subPath === ''
            ? f.subsystem !== ''
            : f.subsystem.startsWith(subPath + '/')
        )
      : []
  );

  let crumbs = $derived.by(() => {
    if (!subPath) return [];
    const parts = subPath.split('/');
    return parts.map((label, idx) => ({
      label,
      path: parts.slice(0, idx + 1).join('/'),
    }));
  });
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <a href={moduleHref(moduleName)}>{moduleName}</a>
  {#each crumbs as c}
    <span class="sep">/</span>
    <a href={subsystemHref(moduleName, c.path)}>{c.label}</a>
  {/each}
</div>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !detail}
  <p class="muted">Loading subsystem…</p>
{:else}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-body">
      <h1 style="margin: 0 0 0.35rem;" class="mono">{moduleName} / {subPath || '(root)'}</h1>
      {#if currentNode}
        <p class="muted" style="margin: 0;">
          {currentNode.fileCount} files · {currentNode.lineCount.toLocaleString()} lines ({directFiles.length} direct, {nestedFiles.length} in subfolders)
        </p>
      {/if}
    </div>
  </section>

  {#if childNodes.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Subfolders ({childNodes.length})</h2></div>
      <table class="data-table">
        <thead>
          <tr><th>Folder</th><th>Files</th><th>Lines</th></tr>
        </thead>
        <tbody>
          {#each childNodes as ch}
            <tr>
              <td class="mono"><a href={subsystemHref(moduleName, ch.path)}>{ch.name}/</a></td>
              <td>{ch.fileCount}</td>
              <td>{ch.lineCount.toLocaleString()}</td>
            </tr>
          {/each}
        </tbody>
      </table>
    </section>
  {/if}

  <section class="card">
    <div class="card-header"><h2>Files in this folder ({directFiles.length})</h2></div>
    {#if directFiles.length === 0}
      <p class="muted" style="padding: 1rem 1.5rem;">No files directly in this folder; inspect a subfolder above.</p>
    {:else}
      <table class="data-table">
        <thead>
          <tr><th>File</th><th>Kind</th><th>Lines</th><th>Symbols</th></tr>
        </thead>
        <tbody>
          {#each directFiles as f}
            <tr>
              <td class="mono"><a href={fileHref(f.path)}>{f.path.split('/').pop()}</a></td>
              <td>
                <span class="badge badge-neutral">{f.isHeader ? 'header' : 'source'}</span>
                {#if f.isThirdParty}<span class="badge badge-tp">3p</span>{/if}
              </td>
              <td>{f.lines.toLocaleString()}</td>
              <td>{f.symbolCount}</td>
            </tr>
          {/each}
        </tbody>
      </table>
    {/if}
  </section>
{/if}
