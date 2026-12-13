import { mount } from 'svelte';
import App from './App.svelte';
import './core/base.css';

mount(App, { target: document.getElementById('app')! });
