import './app.css';
import { mount } from 'svelte';
import App from './App.svelte';
import { theme } from './lib/theme.svelte';

void theme.init().then(() => {
  mount(App, { target: document.getElementById('app')! });
});
