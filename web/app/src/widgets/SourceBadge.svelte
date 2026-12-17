<script>
  // Widgets.kt sourceBadge: the analog standard, outlined
  let { std } = $props();
</script>

<span class="badge">{std}</span>

<style>
  .badge { display: inline-flex; align-items: center; min-height: 19px; padding: 0 5px; border-radius: 5px;
    border: 1.5px solid var(--badge-line); font: 600 11px var(--mono); letter-spacing: 0.02em; color: var(--text); }
</style>
