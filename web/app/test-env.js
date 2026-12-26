// The tests' environment: node, with the modules as the page gets them. Vitest's own node one takes Svelte's server
// build, where effects never run.
export default { name: 'page', viteEnvironment: 'client', setup: () => ({ teardown() {} }) };
